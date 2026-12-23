`timescale 1ns/1ps
`include "params.vh"

module tb_address_generator;

    reg clk, rst, start_i, advance_i;
    wire [2:0] layer;
    wire [`ADDR_WIDTH-1:0] addr_a, addr_b;
    wire [`TWIDDLE_ADDR_WIDTH-1:0] twiddle_addr;
    wire valid, done;

    address_generator dut (
        .clk(clk), .rst(rst), .start_i(start_i), .advance_i(advance_i), .inv_i(1'b0),
        .layer(layer), .addr_a(addr_a), .addr_b(addr_b),
        .twiddle_addr(twiddle_addr), .valid(valid), .done(done)
    );

    always #5 clk = ~clk;

    integer NUM_LINES = 896;
    reg [2:0] vec_layer [0:895];
    reg [7:0] vec_a     [0:895];
    reg [7:0] vec_b     [0:895];
    reg [7:0] vec_k     [0:895];

    integer i, fd, scan_ret;

    reg [2:0] cap_layer [0:895];
    reg [7:0] cap_a     [0:895];
    reg [7:0] cap_b     [0:895];
    reg [7:0] cap_k     [0:895];
    integer cap_idx;

    integer pass_count, fail_count;
    integer done_seen;

    initial begin
        clk = 0; rst = 1; start_i = 0; advance_i = 0;
        cap_idx = 0; pass_count = 0; fail_count = 0; done_seen = 0;

        fd = $fopen("address_vectors.txt", "r");
        if (fd == 0) begin
            $fatal(1, "ERROR: could not open address_vectors.txt");
        end
        i = 0;
        while (!$feof(fd) && i < NUM_LINES) begin
            scan_ret = $fscanf(fd, "%d %d %d %d\n",
                vec_layer[i], vec_a[i], vec_b[i], vec_k[i]);
            i = i + 1;
        end
        $fclose(fd);
        $display("Loaded %0d vectors", i);

        @(negedge clk);
        rst = 0;
        @(negedge clk);
        start_i = 1;
        @(negedge clk);
        start_i = 0;

        // First address is already valid now, with no advance_i needed.
        // Capture it, then repeatedly pulse advance_i to step through the rest.
        cap_layer[cap_idx] = layer;
        cap_a[cap_idx]     = addr_a;
        cap_b[cap_idx]     = addr_b;
        cap_k[cap_idx]     = twiddle_addr;
        cap_idx = cap_idx + 1;

        while (cap_idx < NUM_LINES && !done_seen) begin
            advance_i = 1;
            @(negedge clk);
            advance_i = 0;

            if (done) begin
                done_seen = 1;
            end else begin
                cap_layer[cap_idx] = layer;
                cap_a[cap_idx]     = addr_a;
                cap_b[cap_idx]     = addr_b;
                cap_k[cap_idx]     = twiddle_addr;
                cap_idx = cap_idx + 1;
            end

            @(negedge clk); // one idle cycle between advances, mimics controller's real 2-cycle-per-butterfly pace
        end

        advance_i = 1;
        @(negedge clk);
        advance_i = 0;
        done_seen = done;

        for (i = 0; i < cap_idx; i = i + 1) begin
            if (cap_layer[i] === vec_layer[i] && cap_a[i] === vec_a[i] &&
                cap_b[i] === vec_b[i] && cap_k[i] === vec_k[i]) begin
                pass_count = pass_count + 1;
            end else begin
                fail_count = fail_count + 1;
                $display("MISMATCH at step %0d: got (layer=%0d a=%0d b=%0d k=%0d), expected (layer=%0d a=%0d b=%0d k=%0d)",
                    i, cap_layer[i], cap_a[i], cap_b[i], cap_k[i],
                    vec_layer[i], vec_a[i], vec_b[i], vec_k[i]);
            end
        end

        $display("----------------------------------------------------");
        $display("address_generator testbench: %0d steps, %0d passed, %0d failed", cap_idx, pass_count, fail_count);
        $display("Total valid cycles observed: %0d (expected 896)", cap_idx);
        $display("done asserted: %s", done_seen ? "YES" : "NO");
        if (fail_count == 0 && cap_idx == 896 && done_seen)
            $display("RESULT: ALL PASS");
        else
            $fatal(1, "RESULT: FAILURES PRESENT OR SEQUENCE LENGTH/DONE MISMATCH");
        $display("----------------------------------------------------");

        $finish;
    end

endmodule