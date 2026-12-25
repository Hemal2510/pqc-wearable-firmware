`timescale 1ns/1ps
module tb_matrix_acvp;
    `include "tb_common.vh"
    reg clk48 = 0, reset_n = 1;
    always #10.4167 clk48 = ~clk48;
    wire busy_trace;
    ntt_top #(.MATRIX(1), .PIPELINED(1), .CLK_DIV_BIT(0)) dut (
        .clk48(clk48), .rst(reset_n), .sclk(sclk), .cs_n(cs_n),
        .mosi(mosi), .miso(miso), .busy_trace(busy_trace)
    );
    reg [11:0] vector [0:9727];
    reg [7:0] seq = 0;
    integer busy_cycles = 0;
    always @(posedge dut.clk) begin
        if (busy_trace)
            busy_cycles = busy_cycles + 1;
        else if (busy_cycles != 0) begin
            $display("Matrix BUSY cycles=%0d", busy_cycles);
            busy_cycles = 0;
        end
    end

    `include "tb_acvp_spi.vh"

    task execute(input [7:0] expected_error);
        begin
            txb[0] = 8'h12;
            txb[2] = 6;
            txb[3] = 0; txb[4] = 0; txb[5] = 0;
            send(8, 0);
            wait_status(expected_error, expected_error ? 4 : 5);
        end
    endtask

    task check_read(input integer slot, input integer offset, input reject, input stale);
        integer i;
        reg [15:0] crc;
        reg [11:0] a, b;
        begin : reading
            txb[0] = 8'h18;
            txb[1] = stale ? seq - 1'b1 : seq;
            txb[2] = slot;
            spi_frame(reject ? 4 : 390);
            if (reject) begin
                if (rxb[3] === 8'ha5)
                    $fatal(1, "invalid or stale result accepted");
                disable reading;
            end
            if (rxb[3] !== 8'ha5)
                $fatal(1, "missing read marker");
            crc = 16'hffff;
            for (i = 0; i < 128; i = i + 1) begin
                a = {rxb[5 + 3*i][3:0], rxb[4 + 3*i]};
                b = {rxb[6 + 3*i], rxb[5 + 3*i][7:4]};
                if (a !== vector[offset + 2*i] || b !== vector[offset + 2*i + 1])
                    $fatal(1, "row=%0d pair=%0d got=%h %h expected=%h %h", slot - 3, i,
                           a, b, vector[offset + 2*i], vector[offset + 2*i+1]);
                crc = crc_byte(crc_byte(crc_byte(crc, rxb[4 + 3*i]),
                                                    rxb[5 + 3*i]), rxb[6 + 3*i]);
            end
            if ({rxb[388], rxb[389]} !== crc)
                $fatal(1, "read CRC mismatch");
        end
    endtask

    task job(input integer offset);
        integer i;
        begin
            for (i = 0; i < 3; i = i + 1)
                load(i, offset + 256*i, 0);
            execute(0);
            check_read(3, 0, 1, 1);
            for (i = 0; i < 4; i = i + 1)
                check_read(3 + i, offset + 3840 + 256*i, 0, 0);
            txb[0] = 8'h16;
            send(4, 0);
            wait_status(0, 4);
            check_read(3, 0, 1, 0);
            if (dut.ctrl_inst.ram_inst.even_bank.words[0] !== 0 ||
                dut.ctrl_inst.ram_inst.odd_bank.words[7*128 - 1] !== 0)
                $fatal(1, "work RAM not scrubbed");
        end
    endtask

    integer i;
    initial begin
        $readmemh("matrix_acvp.hex", vector);
        SCLK_PERIOD_NS = 250;
        #250000;
        txb[0] = 8'h10;
        spi_frame(7);
        if (rxb[4] !== 2 || rxb[5] !== 19)
            $fatal(1, "matrix capability missing");
        for (i = 0; i < 12; i = i + 1)
            load(7 + i, 768 + 256*i, 0);
        job(0);
        job(0);
        load(7, 768, 1);
        execute(4);
        txb[0] = 8'h15;
        send(4, 0);
        wait_status(0, 0);
        for (i = 0; i < 12; i = i + 1)
            load(7 + i, 4864 + 768 + 256*i, 0);
        job(4864);
        reset_n = 0;
        #1000;
        reset_n = 1;
        #250000;
        seq = 0;
        wait_status(0, 0);
        $display("PASS: ACVP matrix expressions, warm reuse, replacement, stale replies, CRC and reset");
        $finish;
    end
endmodule
