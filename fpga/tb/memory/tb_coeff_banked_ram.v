`timescale 1ns/1ps
module tb_coeff_banked_ram;
    reg clk = 0, we_a = 0, we_b = 0;
    always #5 clk = ~clk;
    reg [9:0] addr_a = 0, addr_b = 0;
    reg [15:0] wdata_a, wdata_b;
    wire [15:0] rdata_a, rdata_b;

    coeff_banked_ram dut (.*);

    integer k, stride, first, second;
    initial begin
        @(negedge clk);
        for (k = 0; k < 1024; k = k + 2) begin
            addr_a = k;
            addr_b = k + 1;
            wdata_a = k + 1000;
            wdata_b = k + 1001;
            we_a = 1; we_b = 1;
            @(negedge clk);
        end

        we_a = 0; we_b = 0;
        for (stride = 2; stride <= 128; stride = stride * 2) begin
            for (k = 0; k < 1024; k = k + 1) begin
                if ((k & stride) == 0) begin
                    first = k;
                    second = k + stride;
                    addr_a = first;
                    addr_b = second;
                    @(negedge clk);
                    if (rdata_a !== first + 1000 || rdata_b !== second + 1000)
                        $fatal(1, "pair addressing error (%0d, %0d)", first, second);
                end
            end
        end

        // Same bank, different address: port A owns the cycle.
        addr_a = 0; addr_b = 3;
        wdata_a = 1; wdata_b = 2;
        we_a = 1; we_b = 1;
        @(negedge clk);
        we_a = 0; we_b = 0;
        addr_a = 3; addr_b = 3;
        @(negedge clk);
        if (rdata_a !== 1003 || rdata_b !== 1003)
            $fatal(1, "same-bank write or broadcast read behavior changed");
        addr_a = 0;
        @(negedge clk);
        if (rdata_a !== 1) $fatal(1, "port A lost a bank conflict");
        $display("PASS: four slots, every butterfly bank pair, conflict priority and broadcast");
        $finish;
    end
endmodule
