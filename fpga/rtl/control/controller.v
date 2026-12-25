`include "params.vh"

// v4 changes:
//  * done_o is CLEARED when a new run starts (it used to stay set forever after the first run)
//  * busy_o output
//  * start_inv_i runs the inverse NTT (FIPS 203 Alg. 10) followed by a pass that
//    multiplies every coefficient by 128^-1 mod q = 3303
module controller #(parameter integer PIPELINED = 0, SLOT_BITS = 2, SLOTS = 4) (
    input  wire                        clk,
    input  wire                        rst,

    input  wire                        start_i,       // forward NTT
    input  wire [SLOT_BITS-1:0]                  start_slot,
    input  wire                        start_poly_i,
    input  wire [7:0]                  poly_op,
    input  wire [SLOT_BITS-1:0]                  poly_lhs, poly_rhs,
    input  wire                        start_inv_i,   // inverse NTT (+ scaling)
    output reg                         done_o,
    output wire                        busy_o,

    input  wire                        ext_we,
    input  wire [SLOT_BITS+7:0]                  ext_addr,
    input  wire [15:0]                 ext_wdata,
    output wire [15:0]                 ext_rdata
);

    localparam [`COEFF_WIDTH-1:0] INV_N = 12'd3303;   // 128^-1 mod 3329

    reg [SLOT_BITS-1:0] active_slot;
    reg  ag_start_r;
    reg  ag_advance_r;
    reg  inv_r;
    reg  scale_r;
    reg  [`ADDR_WIDTH-1:0] scale_idx_r;

    wire [2:0] ag_layer;
    wire [`ADDR_WIDTH-1:0] ag_addr_a, ag_addr_b;
    wire [`TWIDDLE_ADDR_WIDTH-1:0] ag_twiddle_addr;
    wire ag_valid;

    address_generator ag_inst (
        .clk(clk), .rst(rst),
        .start_i(ag_start_r), .advance_i(ag_advance_r), .inv_i(inv_r),
        .layer(ag_layer),
        .addr_a(ag_addr_a), .addr_b(ag_addr_b),
        .twiddle_addr(ag_twiddle_addr),
        .valid(ag_valid), .done()
    );

    reg [`ADDR_WIDTH-1:0]         latched_a_r, latched_b_r;
    reg [`TWIDDLE_ADDR_WIDTH-1:0] latched_k_r;

    wire [15:0] ram_rdata_a, ram_rdata_b;

    localparam S_IDLE  = 3'd0;
    localparam S_WAIT  = 3'd2;
    localparam S_LATCH = 3'd3;
    localparam S_EXEC  = 3'd4;
    localparam S_DONE  = 3'd5;
    localparam S_POLY_A     = 4'd6;
    localparam S_POLY_B     = 4'd7;
    localparam S_POLY_CALC  = 4'd8;
    localparam S_POLY_STORE = 4'd9;
    localparam S_WRITE       = 4'd10;
    localparam S_POLY_REDUCE = 4'd11;
    localparam S_POLY_GAMMA  = 4'd12;
    localparam S_POLY_FINAL  = 4'd13;
    reg [3:0] state_r;
    reg [SLOT_BITS-1:0] lhs_slot, rhs_slot;
    reg [7:0] active_op;
    reg [6:0] pair;
    reg [11:0] operand_a0, operand_a1, product0, product1;

    wire poly_cycle = ((state_r >= S_POLY_A) && (state_r <= S_POLY_STORE)) ||
                      (state_r >= S_POLY_REDUCE);
    wire [SLOT_BITS-1:0] pair_slot = state_r == S_POLY_A ? lhs_slot :
                           state_r == S_POLY_B ? rhs_slot : active_slot;
    wire [11:0] gamma, mul0, mul1, sum0, sum1, mac0, mac1;

    gamma_rom factors (.pair_idx_i(pair), .gamma_o(gamma));
    generate if (PIPELINED) begin : staged_base_case
        base_case_staged pair_multiply (
            .clk(clk), .rst(rst), .capture(state_r == S_POLY_CALC),
            .reduce_terms(state_r == S_POLY_REDUCE), .capture_gamma(state_r == S_POLY_GAMMA),
            .a0(operand_a0), .a1(operand_a1), .b0(ram_rdata_a[11:0]),
            .b1(ram_rdata_b[11:0]), .gamma(gamma), .c0(mul0), .c1(mul1)
        );
    end else begin : simple_base_case
        base_case_multiply pair_multiply (
            .a0_i(operand_a0), .a1_i(operand_a1), .b0_i(ram_rdata_a[11:0]),
            .b1_i(ram_rdata_b[11:0]), .gamma_i(gamma), .c0_o(mul0), .c1_o(mul1)
        );
    end endgenerate
    mod_add pair_add0 (.a(operand_a0), .b(ram_rdata_a[11:0]), .result(sum0));
    mod_add pair_add1 (.a(operand_a1), .b(ram_rdata_b[11:0]), .result(sum1));
    mod_add pair_mac0 (.a(product0), .b(ram_rdata_a[11:0]), .result(mac0));
    mod_add pair_mac1 (.a(product1), .b(ram_rdata_b[11:0]), .result(mac1));

    assign busy_o = (state_r != S_IDLE) && (state_r != S_DONE);

    wire ext_access_allowed = (state_r == S_IDLE) || (state_r == S_DONE);

    // read address: in S_LATCH the new address (butterfly pair, or the scaling index), otherwise the latched one
    wire [`ADDR_WIDTH-1:0] ram_addr_a_internal =
        (state_r == S_LATCH) ? (scale_r ? scale_idx_r : ag_addr_a) : latched_a_r;
    wire [`ADDR_WIDTH-1:0] ram_addr_b_internal =
        (state_r == S_LATCH) ? (scale_r ? scale_idx_r : ag_addr_b) : latched_b_r;

    wire [`COEFF_WIDTH-1:0] tw_w;
    twiddle_rom tw_inst (.addr(latched_k_r), .w(tw_w));

    // scaling pass reuses the butterfly: a forced to 0, w = 3303  ->  a_out = b * 3303
    wire [`COEFF_WIDTH-1:0] bf_a_in = scale_r ? {`COEFF_WIDTH{1'b0}} : ram_rdata_a[`COEFF_WIDTH-1:0];
    wire [`COEFF_WIDTH-1:0] bf_w_in = scale_r ? INV_N : tw_w;
    wire                    bf_inv  = scale_r ? 1'b0  : inv_r;

    wire [`COEFF_WIDTH-1:0] bf_a_out, bf_b_out;
    generate if (PIPELINED) begin : staged_butterfly
        butterfly_staged bf_inst (
            .clk(clk), .rst(rst), .capture(state_r == S_EXEC),
            .a(bf_a_in), .b(ram_rdata_b[11:0]), .w(bf_w_in), .inv(bf_inv),
            .a_out(bf_a_out), .b_out(bf_b_out)
        );
    end else begin : simple_butterfly
        butterfly bf_inst (
            .a(bf_a_in), .b(ram_rdata_b[11:0]), .w(bf_w_in), .inv(bf_inv),
            .a_out(bf_a_out), .b_out(bf_b_out)
        );
    end endgenerate

    wire pair_store = state_r == S_POLY_STORE;
    wire butterfly_store = state_r == (PIPELINED ? S_WRITE : S_EXEC);
    wire internal_we_a = butterfly_store || pair_store;
    wire internal_we_b = (butterfly_store && !scale_r) || pair_store;
    wire [15:0] internal_wdata_a = {4'd0, pair_store ? (active_op == 5 ? mac0 : product0) : bf_a_out};
    wire [15:0] internal_wdata_b = {4'd0, pair_store ? (active_op == 5 ? mac1 : product1) : bf_b_out};

    wire [SLOT_BITS+7:0] compute_addr_a = poly_cycle ? {pair_slot, pair, 1'b0} :
                                            {active_slot, ram_addr_a_internal};
    wire [SLOT_BITS+7:0] compute_addr_b = poly_cycle ? {pair_slot, pair, 1'b1} :
                                            {active_slot, ram_addr_b_internal};
    wire [SLOT_BITS+7:0] ram_addr_a_mux = ext_access_allowed ? ext_addr : compute_addr_a;
    wire                   ram_we_a_mux    = ext_access_allowed ? ext_we     : internal_we_a;
    wire [15:0]            ram_wdata_a_mux = ext_access_allowed ? ext_wdata  : internal_wdata_a;

    assign ext_rdata = ram_rdata_a;

    coeff_banked_ram #(.SLOT_BITS(SLOT_BITS), .SLOTS(SLOTS)) ram_inst (
        .clk(clk),
        .addr_a(ram_addr_a_mux), .we_a(ram_we_a_mux), .wdata_a(ram_wdata_a_mux), .rdata_a(ram_rdata_a),
        .addr_b(compute_addr_b), .we_b(internal_we_b), .wdata_b(internal_wdata_b), .rdata_b(ram_rdata_b)
    );

    wire any_start = start_i | start_inv_i | start_poly_i;

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            state_r      <= S_IDLE;
            active_slot  <= 0;
            lhs_slot <= 0; rhs_slot <= 0; active_op <= 0; pair <= 0;
            operand_a0 <= 0; operand_a1 <= 0; product0 <= 0; product1 <= 0;
            ag_start_r   <= 1'b0;
            ag_advance_r <= 1'b0;
            done_o       <= 1'b0;
            inv_r        <= 1'b0;
            scale_r      <= 1'b0;
            scale_idx_r  <= {`ADDR_WIDTH{1'b0}};
            latched_a_r  <= {`ADDR_WIDTH{1'b0}};
            latched_b_r  <= {`ADDR_WIDTH{1'b0}};
            latched_k_r  <= {`TWIDDLE_ADDR_WIDTH{1'b0}};
        end else begin
            ag_start_r   <= 1'b0;
            ag_advance_r <= 1'b0;

            case (state_r)

                S_IDLE, S_DONE: begin
                    done_o <= state_r == S_DONE;
                    if (any_start) begin
                        done_o      <= 0;
                        active_slot <= start_slot;
                        inv_r       <= start_inv_i;
                        if (start_poly_i) begin
                            lhs_slot  <= poly_lhs;
                            rhs_slot  <= poly_rhs;
                            active_op <= poly_op;
                            pair      <= 0;
                            state_r   <= S_POLY_A;
                        end else begin
                            ag_start_r <= 1;
                            state_r    <= S_WAIT;
                        end
                    end
                end

                S_WAIT: begin
                    if (ag_valid)
                        state_r <= S_LATCH;
                end

                S_LATCH: begin
                    if (scale_r) begin
                        latched_a_r <= scale_idx_r;
                        latched_b_r <= scale_idx_r;
                        state_r     <= S_EXEC;
                    end else if (!ag_valid) begin
                        // address generator finished
                        if (inv_r) begin
                            scale_r     <= 1'b1;            // inverse: now the x 3303 pass
                            scale_idx_r <= {`ADDR_WIDTH{1'b0}};
                        end else begin
                            state_r <= S_DONE;
                        end
                    end else begin
                        latched_a_r <= ag_addr_a;
                        latched_b_r <= ag_addr_b;
                        latched_k_r <= ag_twiddle_addr;
                        ag_advance_r <= 1'b1;
                        state_r <= S_EXEC;
                    end
                end

                S_EXEC, S_WRITE: begin
                    if (PIPELINED && state_r == S_EXEC) begin
                        state_r <= S_WRITE;
                    end else if (scale_r) begin
                        if (scale_idx_r == 8'd255) begin
                            scale_r <= 1'b0;
                            state_r <= S_DONE;
                        end else begin
                            scale_idx_r <= scale_idx_r + 1'b1;
                            state_r     <= S_LATCH;
                        end
                    end else begin
                        // Observe terminal generator validity after its registered advance.
                        state_r <= S_LATCH;
                    end
                end

                S_POLY_A: state_r <= S_POLY_B;

                S_POLY_B: begin
                    operand_a0 <= ram_rdata_a[11:0];
                    operand_a1 <= ram_rdata_b[11:0];
                    state_r <= S_POLY_CALC;
                end

                S_POLY_CALC: begin
                    if (PIPELINED && active_op != 4) begin
                        state_r <= S_POLY_REDUCE;
                    end else begin
                        product0 <= active_op == 4 ? sum0 : mul0;
                        product1 <= active_op == 4 ? sum1 : mul1;
                        state_r <= S_POLY_STORE;
                    end
                end

                S_POLY_REDUCE: state_r <= S_POLY_GAMMA;
                S_POLY_GAMMA: state_r <= S_POLY_FINAL;

                S_POLY_FINAL: begin
                    product0 <= mul0;
                    product1 <= mul1;
                    state_r <= S_POLY_STORE;
                end

                S_POLY_STORE: begin
                    if (pair == 127)
                        state_r <= S_DONE;
                    else begin
                        pair <= pair + 1'b1;
                        state_r <= S_POLY_A;
                    end
                end

                default: state_r <= S_IDLE;

            endcase
        end
    end
endmodule
