`timescale 1ns/1ps
`include "params.vh"

module tb_coeff_ram;

    reg clk;
    reg [`ADDR_WIDTH-1:0] addr_a, addr_b;
    reg we_a, we_b;
    reg [15:0] wdata_a, wdata_b;
    wire [15:0] rdata_a, rdata_b;

    coeff_ram dut (
        .clk(clk),
        .addr_a(addr_a), .we_a(we_a), .wdata_a(wdata_a), .rdata_a(rdata_a),
        .addr_b(addr_b), .we_b(we_b), .wdata_b(wdata_b), .rdata_b(rdata_b)
    );

    // Clock: 10ns period
    always #5 clk = ~clk;

    // Stimulus storage
    integer NUM_LINES = 300;
    reg [7:0]  vec_addr_a [0:299];
    reg        vec_we_a   [0:299];
    reg [15:0] vec_wdata_a[0:299];
    reg [7:0]  vec_addr_b [0:299];
    reg        vec_we_b   [0:299];
    reg [15:0] vec_wdata_b[0:299];
    reg [15:0] vec_exp_a  [0:299];
    reg [15:0] vec_exp_b  [0:299];

    integer i;
    integer fd;
    integer scan_ret;

    // Capture arrays for actual DUT output (1-cycle-delayed rdata)
    reg [15:0] cap_rdata_a [0:299];
    reg [15:0] cap_rdata_b [0:299];
    integer cap_idx;

    integer pass_count, fail_count;

    initial begin
        clk = 0;
        addr_a = 0; addr_b = 0;
        we_a = 0; we_b = 0;
        wdata_a = 0; wdata_b = 0;
        cap_idx = 0;
        pass_count = 0;
        fail_count = 0;

        // Load golden vectors
        fd = $fopen("coeff_ram_vectors.txt", "r");
        if (fd == 0) begin
            $display("ERROR: could not open coeff_ram_vectors.txt");
            $finish;
        end
        i = 0;
        while (!$feof(fd) && i < NUM_LINES) begin
            scan_ret = $fscanf(fd, "%d %d %d %d %d %d %d %d\n",
                vec_addr_a[i], vec_we_a[i], vec_wdata_a[i],
                vec_addr_b[i], vec_we_b[i], vec_wdata_b[i],
                vec_exp_a[i],  vec_exp_b[i]);
            i = i + 1;
        end
        $fclose(fd);
        $display("Loaded %0d vectors", i);

        // Wait for first rising edge before driving (align to posedge)
        @(negedge clk);

        // Drive each vector on a negedge (so DUT samples clean values at posedge),
        // and capture DUT's rdata_a/rdata_b right after each posedge (previous cycle's result)
        for (i = 0; i < NUM_LINES; i = i + 1) begin
            addr_a  = vec_addr_a[i];
            we_a    = vec_we_a[i];
            wdata_a = vec_wdata_a[i];
            addr_b  = vec_addr_b[i];
            we_b    = vec_we_b[i];
            wdata_b = vec_wdata_b[i];

            @(posedge clk); // DUT samples inputs, updates rdata_a/rdata_b combinationally-registered
            #1; // let rdata settle
            cap_rdata_a[cap_idx] = rdata_a;
            cap_rdata_b[cap_idx] = rdata_b;
            cap_idx = cap_idx + 1;

            @(negedge clk); // move to next stimulus safely
        end

        // Compare: cap_rdata_a[i] should equal vec_exp_a[i-1] (1-cycle latency,
        // i.e. this cycle's captured rdata reflects PREVIOUS cycle's addr/we/wdata)
        // cap_rdata_a[0] has no prior expected value (RAM starts at 0, addr was 0 default) - skip index 0
        for (i = 0; i < cap_idx; i = i + 1) begin
            if (cap_rdata_a[i] === vec_exp_a[i] && cap_rdata_b[i] === vec_exp_b[i]) begin        pass_count = pass_count + 1;
            end else begin
                fail_count = fail_count + 1;
                $display("coeff_ram testbench: %0d steps, %0d passed, %0d failed", cap_idx, pass_count, fail_count);           end
        end

        $display("----------------------------------------------------");
        $display("coeff_ram testbench: %0d steps, %0d passed, %0d failed", cap_idx-1, pass_count, fail_count);
        if (fail_count == 0)
            $display("RESULT: ALL PASS");
        else
            $display("RESULT: FAILURES PRESENT");
        $display("----------------------------------------------------");

        $finish;
    end

endmodule