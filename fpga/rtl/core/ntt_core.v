`include "params.vh"

// ---------------------------------------------------------------------
// ntt_core
// ---------------------------------------------------------------------
// Top-level engine for the base-case multiplication stage of ML-KEM's
// NTT-domain pointwise polynomial multiplication. Wraps THREE coeff_ram
// instances (poly A, poly B, poly C=result) plus gamma_rom and
// base_case_multiply, and an FSM that walks all 128 coefficient pairs.
//
// FSM mirrors the proven S_IDLE/S_LATCH/S_EXEC/S_DONE structure from
// controller.v, with the same two hard-won lessons applied up front:
//   (1) RAM read address is driven COMBINATIONALLY off pair_idx_r during
//       S_LATCH (not registered), so the read isn't a cycle late.
//   (2) Write-back (we_a/we_b/wdata) to ram_c is COMBINATIONAL during
//       S_EXEC (not registered), so it lands on the correct cycle.
//
// External load/readback: ext_sel_i picks which of the three RAMs
// (0=A, 1=B, 2=C) the ext_we/ext_addr/ext_wdata/ext_rdata port talks to,
// muxed onto that RAM's Port A -- active only in S_IDLE/S_DONE, same
// convention as controller.v's ext_* port onto coeff_ram Port A.
//
// IMPORTANT: this assumes coeff_ram.v's true-dual-port interface is
// (clk, we_a, addr_a, wdata_a, rdata_a, we_b, addr_b, wdata_b, rdata_b)
// with an 8-bit address (256 entries) and 1-cycle synchronous read
// latency, matching your existing description of coeff_ram.v. Please
// check the instantiations below against the actual port list and
// adjust names if they differ -- the FSM/timing logic itself does not
// need to change either way.
// ---------------------------------------------------------------------

module ntt_core (
    input  wire        clk,
    input  wire        rst,

    input  wire         start_i,
    output reg           done_o,

    // External load/readback port (muxed onto whichever RAM ext_sel_i
    // picks; only usable while the core is idle or done, i.e. not
    // mid-computation)
    input  wire [1:0]           ext_sel_i,   // 0=A, 1=B, 2=C
    input  wire                 ext_we_i,
    input  wire [`ADDR_WIDTH-1:0] ext_addr_i,
    input  wire [15:0]          ext_wdata_i,
    output reg  [15:0]          ext_rdata_o
);

    // -------------------------------------------------------------
    // FSM states
    // -------------------------------------------------------------
    localparam S_IDLE  = 2'd0;
    localparam S_LATCH = 2'd1;
    localparam S_EXEC  = 2'd2;
    localparam S_DONE  = 2'd3;

    reg [1:0] state_r;
    reg [6:0] pair_idx_r;   // 0..127

    wire ext_active = (state_r == S_IDLE) || (state_r == S_DONE);

    // -------------------------------------------------------------
    // Per-RAM external write enables (only the selected RAM gets we_a
    // asserted, and only while ext_active)
    // -------------------------------------------------------------
    wire ext_we_a = ext_active && ext_we_i && (ext_sel_i == 2'd0);
    wire ext_we_b = ext_active && ext_we_i && (ext_sel_i == 2'd1);
    wire ext_we_c = ext_active && ext_we_i && (ext_sel_i == 2'd2);

    // -------------------------------------------------------------
    // Internal compute-side addresses/data (driven during S_LATCH/S_EXEC)
    // -------------------------------------------------------------
    wire [`ADDR_WIDTH-1:0] compute_addr_a0 = {pair_idx_r, 1'b0}; // 2*idx
    wire [`ADDR_WIDTH-1:0] compute_addr_a1 = {pair_idx_r, 1'b1}; // 2*idx+1

    // -------------------------------------------------------------
    // Port-A / Port-B address muxing: external access when idle/done,
    // internal compute access when running.
    // -------------------------------------------------------------
    wire [`ADDR_WIDTH-1:0] ram_a_addr_a = ext_active ? ext_addr_i : compute_addr_a0;
    wire [`ADDR_WIDTH-1:0] ram_a_addr_b = ext_active ? ext_addr_i : compute_addr_a1;
    wire [`ADDR_WIDTH-1:0] ram_b_addr_a = ext_active ? ext_addr_i : compute_addr_a0;
    wire [`ADDR_WIDTH-1:0] ram_b_addr_b = ext_active ? ext_addr_i : compute_addr_a1;
    wire [`ADDR_WIDTH-1:0] ram_c_addr_a = ext_active ? ext_addr_i : compute_addr_a0;
    wire [`ADDR_WIDTH-1:0] ram_c_addr_b = ext_active ? ext_addr_i : compute_addr_a1;

    // wdata muxed through the SAME ext_active structure as the addresses
    // above -- previously wdata_a/wdata_b on ram_a/ram_b were wired
    // directly to the raw ext_wdata_i port with no matching mux stage,
    // while addr_a/addr_b went through the ext_active ternary. That
    // asymmetric logic depth let address and data desync by a delta
    // cycle on alternating writes under Icarus's scheduling, corrupting
    // every other coefficient during load (confirmed via a clock-
    // synchronized RAM write-port monitor: addr=1 arrived paired with
    // wdata meant for addr=2, while addr=0/2/4... were fine).
    wire [15:0] ram_a_wdata_a = ext_active ? ext_wdata_i : 16'd0;
    wire [15:0] ram_b_wdata_a = ext_active ? ext_wdata_i : 16'd0;

    wire [15:0] ram_a_rdata_a, ram_a_rdata_b;
    wire [15:0] ram_b_rdata_a, ram_b_rdata_b;
    wire [15:0] ram_c_rdata_a, ram_c_rdata_b;

    // -------------------------------------------------------------
    // Compute pipeline (combinational, valid during S_EXEC once the
    // 1-cycle RAM read latency from S_LATCH has elapsed)
    // -------------------------------------------------------------
    wire [11:0] a0 = ram_a_rdata_a[11:0];
    wire [11:0] a1 = ram_a_rdata_b[11:0];
    wire [11:0] b0 = ram_b_rdata_a[11:0];
    wire [11:0] b1 = ram_b_rdata_b[11:0];

    wire [11:0] gamma;
    gamma_rom u_gamma_rom (
        .pair_idx_i (pair_idx_r),
        .gamma_o    (gamma)
    );

    wire [11:0] c0, c1;
    base_case_multiply u_base_case_multiply (
        .a0_i    (a0),
        .a1_i    (a1),
        .b0_i    (b0),
        .b1_i    (b1),
        .gamma_i (gamma),
        .c0_o    (c0),
        .c1_o    (c1)
    );

    // Write-back to ram_c is combinational during S_EXEC -- lesson
    // learned from controller.v: registering this shifts it a cycle
    // late and writes the wrong address/data.
    wire ram_c_we_a = ext_we_c || (state_r == S_EXEC);
    wire ram_c_we_b = ext_we_c || (state_r == S_EXEC);
    wire [15:0] ram_c_wdata_a = ext_active ? ext_wdata_i : {4'b0, c0};
    wire [15:0] ram_c_wdata_b = ext_active ? ext_wdata_i : {4'b0, c1};

    // -------------------------------------------------------------
    // RAM instances
    // -------------------------------------------------------------
    coeff_ram u_ram_a (
        .clk    (clk),
        .we_a   (ext_we_a),
        .addr_a (ram_a_addr_a),
        .wdata_a(ram_a_wdata_a),
        .rdata_a(ram_a_rdata_a),
        .we_b   (1'b0),
        .addr_b (ram_a_addr_b),
        .wdata_b(16'd0),
        .rdata_b(ram_a_rdata_b)
    );

    coeff_ram u_ram_b (
        .clk    (clk),
        .we_a   (ext_we_b),
        .addr_a (ram_b_addr_a),
        .wdata_a(ram_b_wdata_a),
        .rdata_a(ram_b_rdata_a),
        .we_b   (1'b0),
        .addr_b (ram_b_addr_b),
        .wdata_b(16'd0),
        .rdata_b(ram_b_rdata_b)
    );

    coeff_ram u_ram_c (
        .clk    (clk),
        .we_a   (ram_c_we_a),
        .addr_a (ram_c_addr_a),
        .wdata_a(ram_c_wdata_a),
        .rdata_a(ram_c_rdata_a),
        .we_b   (ram_c_we_b),
        .addr_b (ram_c_addr_b),
        .wdata_b(ram_c_wdata_b),
        .rdata_b(ram_c_rdata_b)
    );

    // -------------------------------------------------------------
    // External readback mux (only meaningful while ext_active)
    // -------------------------------------------------------------
    always @(*) begin
        case (ext_sel_i)
            2'd0:    ext_rdata_o = ram_a_rdata_a;
            2'd1:    ext_rdata_o = ram_b_rdata_a;
            default: ext_rdata_o = ram_c_rdata_a; // 2'd2 = C
        endcase
    end

    // -------------------------------------------------------------
    // Main FSM
    // -------------------------------------------------------------
    always @(posedge clk or posedge rst) begin
        if (rst) begin
            state_r    <= S_IDLE;
            pair_idx_r <= 7'd0;
            done_o     <= 1'b0;
        end else begin
            case (state_r)
                S_IDLE: begin
                    done_o <= 1'b0;
                    if (start_i) begin
                        pair_idx_r <= 7'd0;
                        state_r    <= S_LATCH;
                    end
                end

                S_LATCH: begin
                    // Read address for pair_idx_r driven combinationally
                    // above; one clock here lets the 1-cycle-latency RAM
                    // read settle before S_EXEC uses the data.
                    state_r <= S_EXEC;
                end

                S_EXEC: begin
                    // c0/c1 computed combinationally and written back to
                    // ram_c this same cycle (see ram_c_we_a/b above).
                    if (pair_idx_r == 7'd127) begin
                        state_r <= S_DONE;
                    end else begin
                        pair_idx_r <= pair_idx_r + 7'd1;
                        state_r    <= S_LATCH;
                    end
                end

                S_DONE: begin
                    done_o <= 1'b1;
                    if (start_i) begin
                        // allow re-trigger directly from S_DONE
                        pair_idx_r <= 7'd0;
                        done_o     <= 1'b0;
                        state_r    <= S_LATCH;
                    end
                end

                default: state_r <= S_IDLE;
            endcase
        end
    end

endmodule