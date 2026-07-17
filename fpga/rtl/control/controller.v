`include "params.vh"

module controller (
    input  wire                        clk,
    input  wire                        rst,

    input  wire                        start_i,
    output reg                         done_o,

    input  wire                        ext_we,
    input  wire [`ADDR_WIDTH-1:0]      ext_addr,
    input  wire [15:0]                 ext_wdata,
    output wire [15:0]                 ext_rdata
);

    reg  ag_start_r;
    reg  ag_advance_r;
    wire [2:0] ag_layer;
    wire [`ADDR_WIDTH-1:0] ag_addr_a, ag_addr_b;
    wire [`TWIDDLE_ADDR_WIDTH-1:0] ag_twiddle_addr;
    wire ag_valid, ag_done;

    address_generator ag_inst (
        .clk(clk), .rst(rst),
        .start_i(ag_start_r),
        .advance_i(ag_advance_r),
        .layer(ag_layer),
        .addr_a(ag_addr_a), .addr_b(ag_addr_b),
        .twiddle_addr(ag_twiddle_addr),
        .valid(ag_valid), .done(ag_done)
    );

    reg [`ADDR_WIDTH-1:0]         latched_a_r, latched_b_r;
    reg [`TWIDDLE_ADDR_WIDTH-1:0] latched_k_r;

    wire [15:0] ram_rdata_a, ram_rdata_b;

    localparam S_IDLE  = 3'd0;
    localparam S_START = 3'd1;
    localparam S_WAIT  = 3'd2;
    localparam S_LATCH = 3'd3;
    localparam S_EXEC  = 3'd4;
    localparam S_DONE  = 3'd5;
    reg [2:0] state_r;

    wire ext_access_allowed = (state_r == S_IDLE) || (state_r == S_DONE);

    // Internal read/write address: NEW address during S_LATCH (starts
    // the read), LATCHED (same, old) address during S_EXEC (write-back
    // target). Purely combinational -- no register delay on this path.
    wire [`ADDR_WIDTH-1:0] ram_addr_a_internal =
        (state_r == S_LATCH) ? ag_addr_a : latched_a_r;
    wire [`ADDR_WIDTH-1:0] ram_addr_b_internal =
        (state_r == S_LATCH) ? ag_addr_b : latched_b_r;

    // Twiddle lookup, keyed off latched_k_r (valid from S_LATCH's capture
    // onward), butterfly output, both combinational.
    wire [`COEFF_WIDTH-1:0] tw_w;
    twiddle_rom tw_inst (
        .addr(latched_k_r),
        .w(tw_w)
    );

    wire [`COEFF_WIDTH-1:0] bf_a_out, bf_b_out;
    butterfly bf_inst (
        .a(ram_rdata_a[`COEFF_WIDTH-1:0]),
        .b(ram_rdata_b[`COEFF_WIDTH-1:0]),
        .w(tw_w),
        .a_out(bf_a_out),
        .b_out(bf_b_out)
    );

    // Write-back is COMBINATIONAL, live during S_EXEC -- no one-cycle
    // registration delay, so it lands on latched_a_r/latched_b_r (the
    // correct, still-current address) at the right time.
    wire internal_we = (state_r == S_EXEC);
    wire [15:0] internal_wdata_a = {4'd0, bf_a_out};
    wire [15:0] internal_wdata_b = {4'd0, bf_b_out};

    wire [`ADDR_WIDTH-1:0] ram_addr_a_mux  = ext_access_allowed ? ext_addr   : ram_addr_a_internal;
    wire                   ram_we_a_mux    = ext_access_allowed ? ext_we    : internal_we;
    wire [15:0]            ram_wdata_a_mux = ext_access_allowed ? ext_wdata : internal_wdata_a;

    assign ext_rdata = ram_rdata_a;

    coeff_ram ram_inst (
        .clk(clk),
        .addr_a(ram_addr_a_mux), .we_a(ram_we_a_mux), .wdata_a(ram_wdata_a_mux), .rdata_a(ram_rdata_a),
        .addr_b(ram_addr_b_internal), .we_b(internal_we), .wdata_b(internal_wdata_b), .rdata_b(ram_rdata_b)
    );

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            state_r      <= S_IDLE;
            ag_start_r   <= 1'b0;
            ag_advance_r <= 1'b0;
            done_o       <= 1'b0;
            latched_a_r  <= {`ADDR_WIDTH{1'b0}};
            latched_b_r  <= {`ADDR_WIDTH{1'b0}};
            latched_k_r  <= {`TWIDDLE_ADDR_WIDTH{1'b0}};
        end else begin
            ag_start_r   <= 1'b0;
            ag_advance_r <= 1'b0;

            case (state_r)

                S_IDLE: begin
                    done_o <= 1'b0;
                    if (start_i) begin
                        ag_start_r <= 1'b1;
                        state_r    <= S_WAIT;
                    end
                end

                S_WAIT: begin
                    if (ag_valid)
                        state_r <= S_LATCH;
                end

                S_LATCH: begin
                    if (!ag_valid) begin
                        // address_generator has finished (DONE) -- don't
                        // latch/process its now-meaningless address output.
                        state_r <= S_DONE;
                    end else begin
                        latched_a_r <= ag_addr_a;
                        latched_b_r <= ag_addr_b;
                        latched_k_r <= ag_twiddle_addr;

                        ag_advance_r <= 1'b1;

                        state_r <= S_EXEC;
                    end
                end

                S_EXEC: begin
                    if (latched_a_r == 8'd0 || latched_b_r == 8'd0 ||
                        latched_a_r == 8'd2 || latched_b_r == 8'd2) begin
                        $display("T=%0t EXEC: layer=%0d a=%0d b=%0d k=%0d rdata_a=%0d rdata_b=%0d w=%0d -> a_out=%0d b_out=%0d",
                            $time, ag_layer, latched_a_r, latched_b_r, latched_k_r,
                            ram_rdata_a, ram_rdata_b, tw_w, bf_a_out, bf_b_out);
                    end

                    if (ag_done)
                        state_r <= S_DONE;
                    else
                        state_r <= S_LATCH;
                end

                S_DONE: begin
                    done_o <= 1'b1;
                    if (start_i) begin
                        ag_start_r <= 1'b1;
                        state_r    <= S_WAIT;
                    end
                end

                default: state_r <= S_IDLE;

            endcase
        end
    end

endmodule