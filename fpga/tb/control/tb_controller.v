`timescale 1ns/1ps
`include "params.vh"

module tb_controller;

    reg clk, rst, start_i;
    wire done_o;

    reg  ext_we;
    reg  [`ADDR_WIDTH-1:0] ext_addr;
    reg  [15:0] ext_wdata;
    wire [15:0] ext_rdata;

    controller dut (
        .clk(clk), .rst(rst),
        .start_i(start_i), .start_slot(2'd0), .start_poly_i(1'b0),
        .poly_op(8'd0), .poly_lhs(2'd0), .poly_rhs(2'd0), .start_inv_i(1'b0), .done_o(done_o),
        .ext_we(ext_we), .ext_addr({2'd0, ext_addr}),
        .ext_wdata(ext_wdata), .ext_rdata(ext_rdata)
    );

    always #5 clk = ~clk;

    integer NUM_COEFFS = 256;
    reg [7:0]  vec_idx   [0:255];
    reg [15:0] vec_in    [0:255];
    reg [15:0] vec_out   [0:255];

    integer i, fd, scan_ret;
    reg [15:0] readback [0:255];
    integer pass_count, fail_count;
    integer timeout_cycles;

    initial begin
        clk = 0; rst = 1; start_i = 0;
        ext_we = 0; ext_addr = 0; ext_wdata = 0;
        pass_count = 0; fail_count = 0;

        fd = $fopen("controller_vectors.txt", "r");
        if (fd == 0) begin
            $fatal(1, "ERROR: could not open controller_vectors.txt");
        end
        i = 0;
        while (!$feof(fd) && i < NUM_COEFFS) begin
            scan_ret = $fscanf(fd, "%d %d %d\n", vec_idx[i], vec_in[i], vec_out[i]);
            i = i + 1;
        end
        $fclose(fd);
        $display("Loaded %0d coefficient vectors", i);

        @(negedge clk);
        rst = 0;
        @(negedge clk);

        // --- Load all 256 input coefficients via external port ---
        // Allowed only while controller is IDLE (true at this point, post-reset).
        for (i = 0; i < NUM_COEFFS; i = i + 1) begin
            ext_addr  = vec_idx[i];
            ext_wdata = vec_in[i];
            ext_we    = 1'b1;
            @(negedge clk);
        end
        ext_we = 1'b0;
        @(negedge clk);

        // --- Kick off the NTT ---
        start_i = 1'b1;
        @(negedge clk);
        start_i = 1'b0;

        // --- Wait for done_o, with a generous timeout ---
        timeout_cycles = 0;
        while (!done_o && timeout_cycles < 5000) begin
            @(negedge clk);
            timeout_cycles = timeout_cycles + 1;
        end

        if (!done_o) begin
            $fatal(1, "ERROR: done_o never asserted within %0d cycles", timeout_cycles);
        end
        $display("done_o asserted after %0d cycles", timeout_cycles);

        // --- Read back all 256 transformed coefficients via external port ---
        // Allowed while controller is in S_DONE.
        ext_we = 1'b0;
        for (i = 0; i < NUM_COEFFS; i = i + 1) begin
            ext_addr = vec_idx[i];
            @(negedge clk);   // address settles
            @(negedge clk);   // 1-cycle coeff_ram read latency
            readback[i] = ext_rdata;
        end

        // --- Compare against golden reference ---
        for (i = 0; i < NUM_COEFFS; i = i + 1) begin
            if (readback[i] === vec_out[i]) begin
                pass_count = pass_count + 1;
            end else begin
                fail_count = fail_count + 1;
                $display("MISMATCH at idx %0d: got %0d, expected %0d", i, readback[i], vec_out[i]);
            end
        end

        $display("----------------------------------------------------");
        $display("controller testbench: %0d coefficients, %0d passed, %0d failed", NUM_COEFFS, pass_count, fail_count);
        if (fail_count == 0)
            $display("RESULT: ALL PASS");
        else
            $fatal(1, "RESULT: FAILURES PRESENT");
        $display("----------------------------------------------------");

        $finish;
    end

endmodule