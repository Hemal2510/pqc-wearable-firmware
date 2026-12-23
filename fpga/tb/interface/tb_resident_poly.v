`timescale 1ns/1ps
module tb_resident_poly #(parameter integer PIPELINED = 0, CLK_DIV_BIT = 1);
    `include "tb_common.vh"
    reg clk48 = 0;
    always #10.4167 clk48 = ~clk48;
    wire done_irq, busy_trace;
    integer busy_cycles = 0;
    always @(posedge dut.clk) begin
        if (busy_trace)
            busy_cycles = busy_cycles + 1;
        else if (busy_cycles != 0) begin
            $display("FPGA busy cycles=%0d", busy_cycles);
            busy_cycles = 0;
        end
    end
    ntt_top #(.PIPELINED(PIPELINED), .CLK_DIV_BIT(CLK_DIV_BIT)) dut (.clk48(clk48), .rst(1'b1), .sclk(sclk), .cs_n(cs_n),
                 .mosi(mosi), .miso(miso), .done_irq(done_irq), .busy_trace(busy_trace));

    reg [15:0] a [0:255], b [0:255], sum [0:255], three_products [0:255];
    reg [7:0] seq = 0;
    integer fd, i;

    function [15:0] crc_byte(input [15:0] crc, input [7:0] value);
        integer j;
        reg [15:0] c;
        begin
            c = crc ^ {value, 8'h00};
            for (j = 0; j < 8; j = j + 1)
                c = c[15] ? (c << 1) ^ 16'h1021 : c << 1;
            crc_byte = c;
        end
    endfunction

    task send_frame(input integer size);
        integer j;
        reg [15:0] crc;
        begin
            crc = 16'hffff;
            for (j = 0; j < size - 2; j = j + 1)
                crc = crc_byte(crc, txb[j]);
            txb[size-2] = crc[15:8];
            txb[size-1] = crc[7:0];
            spi_frame(size);
        end
    endtask

    task status(input [7:0] flags, input [7:0] err, input [7:0] mask);
        begin
            txb[0] = 8'h13;
            spi_frame(6);
            if (rxb[2] !== 8'ha5 || rxb[3] !== seq || (rxb[4] & mask) !== flags || rxb[5] !== err)
                $fatal(1, "Bad status for sequence %h: %h %h %h %h", seq, rxb[2], rxb[3], rxb[4], rxb[5]);
        end
    endtask

    task upload(input [7:0] slot, input which);
        integer j;
        begin
            seq = seq + 1;
            txb[0] = 8'h11; txb[1] = seq; txb[2] = slot;
            txb[3] = 1; txb[4] = 0;
            for (j = 0; j < 256; j = j + 1)
                {txb[5 + 2*j], txb[6 + 2*j]} = which ? b[j] : a[j];
            send_frame(519);
        end
    endtask

    task execute(input [7:0] op, dst, lhs, rhs);
        begin
            seq = seq + 1;
            txb[0] = 8'h12; txb[1] = seq; txb[2] = op;
            txb[3] = dst; txb[4] = lhs; txb[5] = rhs;
            send_frame(8);
        end
    endtask

    task begin_read(input [7:0] slot, input integer length);
        integer j;
        begin
            txb[0] = 8'h14; txb[1] = seq; txb[2] = slot;
            for (j = 3; j < length; j = j + 1) txb[j] = 0;
            spi_frame(length);
        end
    endtask

    task check_read(input [7:0] slot, input multiplied);
        integer j;
        reg [15:0] crc, expected;
        begin
            begin_read(slot, 518);
            if (rxb[3] !== 8'ha5) $fatal(1, "resident result read rejected");
            crc = 16'hffff;
            for (j = 0; j < 256; j = j + 1) begin
                expected = multiplied ? three_products[j] : sum[j];
                if ({rxb[4 + 2*j], rxb[5 + 2*j]} !== expected)
                    $fatal(1, "slot %0d coeff %0d got %0d expected %0d",
                           slot, j, {rxb[4 + 2*j], rxb[5 + 2*j]}, expected);
                crc = crc_byte(crc_byte(crc, rxb[4 + 2*j]), rxb[5 + 2*j]);
            end
            if ({rxb[516], rxb[517]} !== crc) $fatal(1, "bad readback CRC");
        end
    endtask

    initial begin
        fd = $fopen("resident_poly.txt", "r");
        if (!fd) $fatal(1, "Missing schoolbook reference");
        for (i = 0; i < 256; i = i + 1)
            if ($fscanf(fd, "%d %d %d %d", a[i], b[i], sum[i], three_products[i]) != 4)
                $fatal(1, "Bad reference row %0d", i);
        $fclose(fd);

        SCLK_PERIOD_NS = CLK_DIV_BIT == 0 ? 250 : 500;
        #120000;
        upload(4, 0);
        status(0, 3, 15);
        upload(0, 0);
        status(4, 0, 15);
        upload(1, 1);
        status(4, 0, 15);
        execute(3, 2, 0, 1);
        status(4, 4, 15);
        execute(4, 3, 0, 1);
        #120000;
        status(5, 0, 15);
        check_read(3, 0);
        execute(1, 0, 0, 0);
        begin_read(0, 4);
        if (rxb[3] !== 0) $fatal(1, "busy read was accepted");
        #320000;
        status(5, 0, 15);
        execute(1, 1, 1, 0);
        #320000;
        status(5, 0, 15);
        execute(4, 2, 0, 3);
        status(4, 4, 15);
        execute(3, 2, 0, 1);
        #120000;
        status(5, 0, 15);
        repeat (2) begin
            execute(5, 2, 0, 1);
            #120000;
            status(5, 0, 15);
        end
        execute(2, 2, 2, 0);
        #400000;
        status(5, 0, 15);
        check_read(2, 1);
        check_read(3, 0);
        $display("PASS: four resident slots, add, multiply, two MACs, inverse, and busy/domain rejection");
        $finish;
    end
endmodule
