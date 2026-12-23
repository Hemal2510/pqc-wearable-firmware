`timescale 1ns/1ps
module tb_spi_poly #(parameter integer PIPELINED = 0, CLK_DIV_BIT = 1);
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

    reg [15:0] source [0:255];
    reg [15:0] forward [0:255];
    reg [7:0] seq = 0;
    integer fd, i, index;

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

    task finish_frame(input integer size);
        integer j;
        reg [15:0] crc;
        begin
            crc = 16'hffff;
            for (j = 0; j < size - 2; j = j + 1)
                crc = crc_byte(crc, txb[j]);
            txb[size-2] = crc[15:8];
            txb[size-1] = crc[7:0];
        end
    endtask

    task status(input [7:0] flags, input [7:0] error_code);
        begin
            txb[0] = 8'h13;
            spi_frame(6);
            if (rxb[2] !== 8'ha5 || rxb[3] !== seq || rxb[4] !== flags ||
                rxb[5] !== error_code)
                $fatal(1, "status %h %h %h %h, expected seq=%h flags=%h error=%h",
                       rxb[2], rxb[3], rxb[4], rxb[5], seq, flags, error_code);
        end
    endtask

    task load(input [1:0] kind, input ntt_domain);
        integer j;
        begin
            seq = seq + 1;
            txb[0] = 8'h11; txb[1] = seq; txb[2] = ntt_domain ? 8'h80 : 0;
            txb[3] = 1; txb[4] = 0;
            for (j = 0; j < 256; j = j + 1)
                {txb[5 + 2*j], txb[6 + 2*j]} = source[j];
            if (kind == 3) {txb[5], txb[6]} = 16'd3329;
            finish_frame(519);
            if (kind == 2) txb[518] = txb[518] ^ 1;
            if (kind == 1) spi_frame_x(104, 5);
            else spi_frame(519);
        end
    endtask

    task run(input [7:0] op);
        begin
            seq = seq + 1;
            txb[0] = 8'h12; txb[1] = seq; txb[2] = op;
            txb[3] = 0; txb[4] = 0; txb[5] = 0;
            finish_frame(8);
            spi_frame(8);
        end
    endtask

    task readback(input inverse);
        integer j;
        reg [15:0] crc, expected;
        begin
            txb[0] = 8'h14; txb[1] = seq; txb[2] = 0;
            for (j = 3; j < 518; j = j + 1) txb[j] = 0;
            spi_frame(518);
            if (rxb[3] !== 8'ha5) $fatal(1, "result read rejected");
            crc = 16'hffff;
            for (j = 0; j < 256; j = j + 1) begin
                expected = inverse ? source[j] : forward[j];
                if ({rxb[4 + 2*j], rxb[5 + 2*j]} !== expected)
                    $fatal(1, "inverse=%0d coefficient=%0d got=%h expected=%h",
                           inverse, j, {rxb[4 + 2*j], rxb[5 + 2*j]}, expected);
                crc = crc_byte(crc_byte(crc, rxb[4 + 2*j]), rxb[5 + 2*j]);
            end
            if ({rxb[516], rxb[517]} !== crc)
                $fatal(1, "bad readback CRC");
        end
    endtask

    initial begin
        fd = $fopen("controller_vectors.txt", "r");
        if (!fd) $fatal(1, "Missing reference vectors");
        for (i = 0; i < 256; i = i + 1)
            if ($fscanf(fd, "%d %d %d", index, source[i], forward[i]) != 3 ||
                index != i)
                $fatal(1, "Bad vector row %0d", i);
        $fclose(fd);

        SCLK_PERIOD_NS = CLK_DIV_BIT == 0 ? 250 : 500;
        #100000;
        txb[0] = 8'h10;
        spi_frame(7);
        if (rxb[6] !== (CLK_DIV_BIT == 0 ? 8'h03 : 8'h01))
            $fatal(1, "bad clock capability flags");
        if ({rxb[2], rxb[3], rxb[4], rxb[5]} !== 32'ha55a0104)
            $fatal(1, "bad capability response");
        run(1);
        status(0, 4);
        load(1, 0);
        status(0, 1);
        load(2, 0);
        status(0, 1);
        load(3, 0);
        status(0, 3);
        load(0, 0);
        status(4, 0);
        run(1);
        status(2, 0);
        #320000;
        status(5, 0);
        readback(0);
        run(2);
        if (done_irq !== 0) $fatal(1, "stale DONE level");
        #400000;
        status(5, 0);
        readback(1);
        run(2);
        status(4, 4);
        seq = seq + 1;
        txb[0] = 8'h15; txb[1] = seq;
        finish_frame(4);
        spi_frame(4);
        #110000;
        status(0, 0);
        fd = $fopen("inverse_poly.txt", "r");
        if (!fd) $fatal(1, "Missing independent inverse reference");
        for (i = 0; i < 256; i = i + 1)
            if ($fscanf(fd, "%d %d", source[i], forward[i]) != 2)
                $fatal(1, "Bad inverse vector row %0d", i);
        $fclose(fd);
        load(0, 1);
        status(4, 0);
        run(2);
        #400000;
        status(5, 0);
        readback(0);
        $display("PASS: guarded whole-top SPI, malformed frames, independent forward/inverse, CRC and recovery");
        $finish;
    end
endmodule
