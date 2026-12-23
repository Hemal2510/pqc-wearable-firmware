`include "params.vh"
`timescale 1ns/1ps

// ---------------------------------------------------------------------
// tb_ntt_core
// ---------------------------------------------------------------------
// Drives ntt_core.v directly via its ext_sel/ext_we/ext_addr/ext_wdata
// port (no SPI layer involved -- this tests the core in isolation,
// same philosophy as your math/ layer testbenches testing modules
// standalone before top-level integration).
//
// Flow:
//   1. Load poly A (256 coeffs) into RAM A via ext port (ext_sel=0)
//   2. Load poly B (256 coeffs) into RAM B via ext port (ext_sel=1)
//   3. Pulse start_i, wait for done_o
//   4. Read back poly C (256 coeffs) via ext port (ext_sel=2)
//   5. Compare against golden C computed in Python (base_case_multiply
//      ground truth, fixed seed=42, gamma[i] = 17^(2*bitrev7(i)+1) mod q)
// ---------------------------------------------------------------------

module tb_ntt_core;

    reg clk;
    reg rst;

    reg         start_i;
    wire        done_o;

    reg  [1:0]  ext_sel_i;
    reg         ext_we_i;
    reg  [`ADDR_WIDTH-1:0] ext_addr_i;
    reg  [15:0] ext_wdata_i;
    wire [15:0] ext_rdata_o;

    ntt_core dut (
        .clk         (clk),
        .rst         (rst),
        .start_i     (start_i),
        .done_o      (done_o),
        .ext_sel_i   (ext_sel_i),
        .ext_we_i    (ext_we_i),
        .ext_addr_i  (ext_addr_i),
        .ext_wdata_i (ext_wdata_i),
        .ext_rdata_o (ext_rdata_o)
    );

    // 100 MHz-ish sim clock
    always #5 clk = ~clk;

    reg [15:0] A_golden [0:255];
    reg [15:0] B_golden [0:255];
    reg [15:0] C_golden [0:255];

    `include "golden_basecase_vectors.vh"

    integer i;
    integer errors;

    initial begin
        clk = 0;
        rst = 1;
        start_i = 0;
        ext_sel_i = 2'd0;
        ext_we_i = 0;
        ext_addr_i = {`ADDR_WIDTH{1'b0}};
        ext_wdata_i = 16'd0;
        errors = 0;

        repeat (3) @(posedge clk);
        rst = 0;
        repeat (3) @(posedge clk);

        // Load poly A into RAM A (ext_sel=0)
        for (i = 0; i < 256; i = i + 1) begin
            @(posedge clk);
            ext_sel_i   = 2'd0;
            ext_we_i    = 1'b1;
            ext_addr_i  = i[`ADDR_WIDTH-1:0];
            ext_wdata_i = A_golden[i];
        end
        @(posedge clk);
        ext_we_i = 1'b0;
        $display("Poly A loaded (256 coefficients)");

        // Load poly B into RAM B (ext_sel=1)
        for (i = 0; i < 256; i = i + 1) begin
            @(posedge clk);
            ext_sel_i   = 2'd1;
            ext_we_i    = 1'b1;
            ext_addr_i  = i[`ADDR_WIDTH-1:0];
            ext_wdata_i = B_golden[i];
        end
        @(posedge clk);
        ext_we_i = 1'b0;
        $display("Poly B loaded (256 coefficients)");

        // Kick off computation
        @(posedge clk);
        start_i = 1'b1;
        @(posedge clk);
        start_i = 1'b0;

        // Wait for done_o
        wait (done_o == 1'b1);
        @(posedge clk);
        $display("done_o asserted, base-case multiply complete");

        // Read back poly C and compare
        ext_sel_i = 2'd2;
        for (i = 0; i < 256; i = i + 1) begin
            @(posedge clk);
            ext_addr_i = i[`ADDR_WIDTH-1:0];
            @(posedge clk); // 1-cycle RAM read latency
            @(posedge clk); // extra settle cycle for ext_rdata_o mux
            if (ext_rdata_o !== C_golden[i]) begin
                $display("MISMATCH at idx %0d: got %0d, expected %0d",
                          i, ext_rdata_o, C_golden[i]);
                errors = errors + 1;
            end
        end

        $display("----------------------------------------------------");
        $display("tb_ntt_core: 256 coefficients, %0d passed, %0d failed",
                   256 - errors, errors);
        if (errors == 0)
            $display("RESULT: ALL PASS");
        else
            $fatal(1, "RESULT: FAILURES PRESENT");
        $display("----------------------------------------------------");

        $finish;
    end

endmodule