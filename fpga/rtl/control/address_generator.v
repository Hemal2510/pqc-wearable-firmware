`include "params.vh"

// v4: inv_i = 1 runs the layers in the inverse order of FIPS 203 Algorithm 10
//   forward: len = 128,64,...,2   twiddle index k = 1,2,...,127 (counts up)
//   inverse: len = 2,4,...,128    twiddle index k = 127,126,...,1 (counts down)
module address_generator (
    input  wire                              clk,
    input  wire                              rst,
    input  wire                              start_i,
    input  wire                              advance_i,
    input  wire                              inv_i,

    output wire [2:0]                        layer,
    output wire [`ADDR_WIDTH-1:0]            addr_a,
    output wire [`ADDR_WIDTH-1:0]            addr_b,
    output wire [`TWIDDLE_ADDR_WIDTH-1:0]    twiddle_addr,
    output wire                              valid,
    output wire                              done
);
    localparam IDLE = 2'd0;
    localparam RUN  = 2'd1;
    localparam DONE = 2'd2;

    reg [1:0]  state_r;
    reg [2:0]  layer_r;
    reg [`ADDR_WIDTH-1:0] start_r;
    reg [`ADDR_WIDTH-1:0] pos_r;
    reg [`TWIDDLE_ADDR_WIDTH-1:0] k_r;
    reg        inv_r;

    wire [`ADDR_WIDTH-1:0] len_w = inv_r ? (8'd2 << layer_r) : (8'd128 >> layer_r);

    assign layer        = layer_r;
    assign addr_a       = start_r + pos_r;
    assign addr_b       = addr_a + len_w;
    assign twiddle_addr = k_r;
    assign valid        = (state_r == RUN);
    assign done         = (state_r == DONE);

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            state_r <= IDLE;
            layer_r <= 3'd0;
            start_r <= {`ADDR_WIDTH{1'b0}};
            pos_r   <= {`ADDR_WIDTH{1'b0}};
            k_r     <= 7'd1;
            inv_r   <= 1'b0;
        end else begin
            case (state_r)
                IDLE, DONE: begin
                    if (start_i) begin
                        state_r <= RUN;
                        layer_r <= 3'd0;
                        start_r <= {`ADDR_WIDTH{1'b0}};
                        pos_r   <= {`ADDR_WIDTH{1'b0}};
                        inv_r   <= inv_i;
                        k_r     <= inv_i ? 7'd127 : 7'd1;
                    end
                end

                RUN: begin
                    if (advance_i) begin
                        if (pos_r == len_w - 1'b1) begin
                            pos_r <= {`ADDR_WIDTH{1'b0}};
                            if (start_r + 2*len_w >= `N) begin
                                start_r <= {`ADDR_WIDTH{1'b0}};
                                if (layer_r == 3'd6) begin
                                    state_r <= DONE;
                                end else begin
                                    layer_r <= layer_r + 1'b1;
                                    k_r     <= inv_r ? (k_r - 1'b1) : (k_r + 1'b1);
                                end
                            end else begin
                                start_r <= start_r + 2*len_w;
                                k_r     <= inv_r ? (k_r - 1'b1) : (k_r + 1'b1);
                            end
                        end else begin
                            pos_r <= pos_r + 1'b1;
                        end
                    end
                end

                default: state_r <= IDLE;
            endcase
        end
    end
endmodule
