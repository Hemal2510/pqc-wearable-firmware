`include "params.vh"

module top (
    input  wire clk48,
    output wire led_red_n,
    output wire led_green_n,
    output wire led_blue_n
);

    localparam [`COEFF_WIDTH-1:0] TEST_A = 1;
    localparam [`COEFF_WIDTH-1:0] TEST_B = 1;
    localparam [`COEFF_WIDTH-1:0] TEST_W = 1;
    localparam [`COEFF_WIDTH-1:0] EXPECTED_A_OUT = 2;
    localparam [`COEFF_WIDTH-1:0] EXPECTED_B_OUT = 0;

    wire [`COEFF_WIDTH-1:0] a_out, b_out;

    butterfly dut (
        .a(TEST_A), .b(TEST_B), .w(TEST_W),
        .a_out(a_out), .b_out(b_out)
    );

    reg pass_r = 1'b0;
    reg [3:0] settle_r = 4'd0;

    always @(posedge clk48) begin
        if (settle_r < 4'd8) begin
            settle_r <= settle_r + 1'b1;
        end else begin
            pass_r <= (a_out == EXPECTED_A_OUT) && (b_out == EXPECTED_B_OUT);
        end
    end

    assign led_green_n = ~pass_r;
    assign led_red_n    = pass_r;
    assign led_blue_n   = 1'b1;

endmodule
