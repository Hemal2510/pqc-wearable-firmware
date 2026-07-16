`include "params.vh"

module address_generator (
    input  wire                              clk,
    input  wire                              rst,
    input  wire                              start_i,
    input  wire                              advance_i,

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

    wire [`ADDR_WIDTH-1:0] len_w = 8'd128 >> layer_r;

    assign layer        = layer_r;
    assign addr_a        = start_r + pos_r;
    assign addr_b        = addr_a + len_w;
    assign twiddle_addr  = k_r;
    assign valid         = (state_r == RUN);
    assign done          = (state_r == DONE);

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            state_r <= IDLE;
            layer_r <= 3'd0;
            start_r <= {`ADDR_WIDTH{1'b0}};
            pos_r   <= {`ADDR_WIDTH{1'b0}};
            k_r     <= {`TWIDDLE_ADDR_WIDTH{1'b0}} + 1'b1;
        end else begin
            case (state_r)

                IDLE: begin
                    if (start_i) begin
                        state_r <= RUN;
                        layer_r <= 3'd0;
                        start_r <= {`ADDR_WIDTH{1'b0}};
                        pos_r   <= {`ADDR_WIDTH{1'b0}};
                        k_r     <= {`TWIDDLE_ADDR_WIDTH{1'b0}} + 1'b1;
                    end
                end

                RUN: begin
                    // Hold current (layer, addr_a, addr_b, twiddle_addr) unless
                    // the controller explicitly requests the next butterfly.
                    if (advance_i) begin
                        if (pos_r == len_w - 1'b1) begin
                            pos_r <= {`ADDR_WIDTH{1'b0}};

                            if (start_r + 2*len_w >= `N) begin
                                start_r <= {`ADDR_WIDTH{1'b0}};
                                if (layer_r == 3'd6) begin
                                    state_r <= DONE;
                                end else begin
                                    layer_r <= layer_r + 1'b1;
                                    k_r     <= k_r + 1'b1;
                                end
                            end else begin
                                start_r <= start_r + 2*len_w;
                                k_r     <= k_r + 1'b1;
                            end
                        end else begin
                            pos_r <= pos_r + 1'b1;
                        end
                    end
                    // advance_i == 0: state_r, layer_r, start_r, pos_r, k_r all hold
                end

                DONE: begin
                    if (start_i) begin
                        state_r <= RUN;
                        layer_r <= 3'd0;
                        start_r <= {`ADDR_WIDTH{1'b0}};
                        pos_r   <= {`ADDR_WIDTH{1'b0}};
                        k_r     <= {`TWIDDLE_ADDR_WIDTH{1'b0}} + 1'b1;
                    end
                end

                default: state_r <= IDLE;

            endcase
        end
    end

endmodule