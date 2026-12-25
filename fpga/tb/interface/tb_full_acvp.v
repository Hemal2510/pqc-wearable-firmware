`timescale 1ns/1ps
module tb_full_acvp;
    `include "tb_common.vh"
    reg clk48 = 0, reset_n = 1;
    always #10.4167 clk48 = ~clk48;
    wire busy_trace;
    ntt_top #(.MATRIX(1), .FULL(1), .PIPELINED(1), .CLK_DIV_BIT(0)) dut (
        .clk48(clk48), .rst(reset_n), .sclk(sclk), .cs_n(cs_n),
        .mosi(mosi), .miso(miso), .busy_trace(busy_trace)
    );
    reg [11:0] vector [0:9727];
    reg [7:0] answer [0:2367];
    reg [7:0] seq = 0;
    integer busy_cycles = 0;
    always @(posedge dut.clk) begin
        if (busy_trace)
            busy_cycles = busy_cycles + 1;
        else if (busy_cycles != 0) begin
            if (busy_cycles > 1200)
                $display("Full encapsulation BUSY cycles=%0d", busy_cycles);
            busy_cycles = 0;
        end
    end
    `include "tb_acvp_spi.vh"

    task key_load(input integer case_index);
        integer i;
        begin
            for (i = 0; i < 12; i = i + 1)
                load(7 + i, case_index * 4864 + 768 + 256*i, 0);
            txb[0] = 8'h19;
            for (i = 0; i < 32; i = i + 1)
                txb[i + 2] = answer[case_index * 1184 + i];
            send(36, 0);
            wait_status(0, 4);
        end
    endtask

    task encaps(input integer case_index, input corrupt, input [7:0] expected_error,
                input [3:0] expected_flags);
        integer i;
        begin
            txb[0] = 8'h1a;
            for (i = 0; i < 32; i = i + 1)
                txb[i + 2] = answer[case_index * 1184 + 32 + i];
            send(36, corrupt);
            wait_status(expected_error, expected_flags);
        end
    endtask

    task read_output(input integer case_index, input reject, input stale);
        integer i;
        reg [15:0] crc;
        begin : reading
            txb[0] = 8'h1b;
            txb[1] = stale ? seq - 1'b1 : seq;
            txb[2] = 0;
            spi_frame(reject ? 4 : 1126);
            if (reject) begin
                if (rxb[3] === 8'ha5) $fatal(1, "unavailable or stale encapsulation read");
                disable reading;
            end
            if (rxb[3] !== 8'ha5) $fatal(1, "missing full encapsulation marker");
            crc = 16'hffff;
            for (i = 0; i < 1120; i = i + 1) begin
                if (rxb[4+i] !== answer[case_index * 1184 + 64 + i])
                    $fatal(1, "case %0d byte %0d received %h expected %h", case_index, i,
                           rxb[4+i], answer[case_index * 1184 + 64 + i]);
                crc = crc_byte(crc, rxb[4+i]);
            end
            if ({rxb[1124],rxb[1125]} !== crc) $fatal(1, "bad full response CRC");
        end
    endtask

    task clean;
        integer i;
        begin
            txb[0] = 8'h16;
            send(4, 0);
            wait_status(0, 4);
            for (i = 0; i < 1120; i = i + 1)
                if (dut.full_encapsulation.engine.response[i] !== 0)
                    $fatal(1, "warm cleanup left response byte %0d", i);
            for (i = 0; i < 1024; i = i + 1)
                if (dut.full_encapsulation.engine.errors[i] !== 0)
                    $fatal(1, "warm cleanup left an error sample %0d", i);
            for (i = 0; i < 896; i = i + 1)
                if (dut.ctrl_inst.ram_inst.even_bank.words[i] !== 0 ||
                    dut.ctrl_inst.ram_inst.odd_bank.words[i] !== 0)
                    $fatal(1, "warm cleanup left a polynomial coefficient %0d", i);
            if (dut.full_encapsulation.engine.m !== 0 ||
                dut.full_encapsulation.engine.seed !== 0)
                $fatal(1, "warm cleanup left secret state");
            read_output(0, 1, 0);
        end
    endtask

    task abort_job;
        integer i;
        begin
            txb[0] = 8'h1a;
            for (i = 0; i < 32; i = i + 1)
                txb[i + 2] = answer[32 + i];
            send(36, 0);
            #25000;
            if (!busy_trace) $fatal(1, "encapsulation was not active before abort");
            txb[0] = 8'h15;
            send(4, 0);
            wait_status(0, 0);
            read_output(0, 1, 0);
        end
    endtask

    initial begin
        $readmemh("matrix_acvp.hex", vector);
        $readmemh("full_acvp.hex", answer);
        SCLK_PERIOD_NS = 250;
        #250000;
        txb[0] = 8'h10;
        spi_frame(7);
        if (rxb[4] !== 3 || rxb[5] !== 19 || !rxb[6][3])
            $fatal(1, "full encapsulation capability missing");
        encaps(0, 0, 4, 0);
        key_load(0);
        encaps(0, 1, 1, 4);
        read_output(0, 1, 0);
        encaps(0, 0, 0, 5);
        read_output(0, 1, 1);
        read_output(0, 0, 0);
        clean();
        encaps(0, 0, 0, 5);
        read_output(0, 0, 0);
        clean();
        abort_job();
        encaps(0, 0, 4, 0);
        key_load(1);
        encaps(1, 0, 0, 5);
        read_output(1, 0, 0);
        reset_n = 0;
        #1000;
        reset_n = 1;
        #250000;
        seq = 0;
        wait_status(0, 0);
        encaps(1, 0, 4, 0);
        $display("PASS: byte-exact full ACVP encapsulation, warm cache, cleanup and reset");
        $finish;
    end

    initial begin
        #100000000;
        $fatal(1, "full encapsulation test timeout");
    end
endmodule
