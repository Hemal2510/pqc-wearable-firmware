`timescale 1ns/1ps
`include "params.vh"

module tb_address_generator;

    reg clk;
    reg rst;
    reg start_i;

    wire [2:0] layer;
    wire [`ADDR_WIDTH-1:0] addr_a, addr_b;
    wire [`TWIDDLE_ADDR_WIDTH-1:0] twiddle_addr;
    wire valid, done;

    address_generator dut (
        .clk(clk), .rst(rst), .start_i(start_i),
        .layer(layer), .addr_a(addr_a), .addr_b(addr_b),
        .twiddle_addr(twiddle_addr), .valid(valid), .done(done)
    );

    initial clk = 0;
    always #5 clk = ~clk;

    integer fd, scan_result;
    integer exp_layer, exp_a, exp_b, exp_k;
    integer test_count, pass_count, fail_count;
    integer valid_count;

    initial begin
        test_count = 0; pass_count = 0; fail_count = 0; valid_count = 0;

        fd = $fopen("address_vectors.txt", "r");
        if (fd == 0) begin
            $display("ERROR: could not open address_vectors.txt");
            $finish;
        end

        rst = 1; start_i = 0;
        @(posedge clk); #1;
        @(posedge clk); #1;
        rst = 0;
        @(posedge clk); #1;

        start_i = 1;
        @(posedge clk); #1;
        start_i = 0;

        while (!done) begin
            @(negedge clk);
            if (valid) begin
                scan_result = $fscanf(fd, "%d %d %d %d\n", exp_layer, exp_a, exp_b, exp_k);
                if (scan_result == 4) begin
                    test_count = test_count + 1;
                    valid_count = valid_count + 1;
                    if (layer === exp_layer[2:0] &&
                        addr_a === exp_a[`ADDR_WIDTH-1:0] &&
                        addr_b === exp_b[`ADDR_WIDTH-1:0] &&
                        twiddle_addr === exp_k[`TWIDDLE_ADDR_WIDTH-1:0]) begin
                        pass_count = pass_count + 1;
                    end else begin
                        fail_count = fail_count + 1;
                        $display("FAIL step=%0d  expected=(layer=%0d,a=%0d,b=%0d,k=%0d)  got=(layer=%0d,a=%0d,b=%0d,k=%0d)",
                                  test_count, exp_layer, exp_a, exp_b, exp_k,
                                  layer, addr_a, addr_b, twiddle_addr);
                    end
                end
            end
        end

        $fclose(fd);

        $display("----------------------------------------------------");
        $display("address_generator testbench: %0d steps, %0d passed, %0d failed",
                  test_count, pass_count, fail_count);
        $display("Total valid cycles observed: %0d (expected 896)", valid_count);
        $display("done asserted: %0s", done ? "YES" : "NO");
        if (fail_count == 0 && valid_count == 896 && done)
            $display("RESULT: ALL PASS");
        else
            $display("RESULT: FAILURES PRESENT OR SEQUENCE LENGTH/DONE MISMATCH");
        $display("----------------------------------------------------");

        $finish;
    end

endmodule