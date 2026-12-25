`timescale 1ns/1ps
module tb_keccak_sponge;
    reg clk = 0;
    always #20.8333 clk = ~clk;
    reg rst = 1, start = 0, clear = 0, empty = 0;
    reg in_valid = 0, in_last = 0, out_ready = 0;
    reg [1:0] mode;
    reg [7:0] in_byte;
    wire in_ready, out_valid;
    wire [7:0] out_byte;
    keccak_sponge dut (.*);
    reg [7:0] golden [0:1679];
    integer i, t, length, output_length, offset;

    initial begin
        $readmemh("keccak_fips202.hex", golden);
        repeat (3) @(negedge clk);
        rst = 0;
        offset = 0;
        for (t = 0; t < 12; t = t + 1) begin
            mode = t / 3;
            case (t % 3)
                0: length = 0;
                1: length = mode == 1 ? 72 : (mode == 2 ? 168 : 136);
                default: length = 1184;
            endcase
            output_length = mode == 0 ? 32 : (mode == 1 ? 64 : 232);
            empty = length == 0;
            start = 1;
            @(negedge clk);
            start = 0;
            for (i = 0; i < length; i = i + 1) begin
                while (!in_ready) @(negedge clk);
                in_valid = 1;
                in_last = i == length - 1;
                in_byte = (i * 137 + 23) & 255;
                @(negedge clk);
                in_valid = 0;
            end
            for (i = 0; i < output_length; i = i + 1) begin
                if ((i % 13) == 0) @(negedge clk);
                while (!out_valid) @(negedge clk);
                if (out_byte !== golden[offset+i])
                    $fatal(1, "FIPS 202 mode %0d length %0d byte %0d got %h expected %h",
                           mode, length, i, out_byte, golden[offset+i]);
                out_ready = 1;
                @(negedge clk);
                out_ready = 0;
            end
            offset = offset + output_length;
            clear = 1;
            @(negedge clk);
            clear = 0;
            repeat (27) @(negedge clk);
            if (in_ready || out_valid || dut.lanes[0] !== 0 || dut.lanes[24] !== 0)
                $fatal(1, "clear did not remove sponge state");
        end
        $display("PASS: FIPS 202 sponge modes, full-block padding, multi-block squeeze and clear");
        $finish;
    end

    initial begin
        #50000000;
        $fatal(1, "Keccak test timeout");
    end
endmodule
