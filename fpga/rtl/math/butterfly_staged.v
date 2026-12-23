`include "params.vh"

// Register the DSP product before Barrett reduction and writeback.
module butterfly_staged (
    input wire clk, rst, capture, inv,
    input wire [11:0] a, b, w,
    output wire [11:0] a_out, b_out
);
    wire [11:0] inverse_sum, inverse_diff;
    wire [11:0] multiplier_input = inv ? inverse_diff : b;
    reg [23:0] product;
    reg [11:0] old_a, sum;
    reg inverse;
    wire [11:0] reduced, forward_sum, forward_diff;

    mod_add inverse_add (.a(a), .b(b), .result(inverse_sum));
    mod_sub inverse_sub (.a(b), .b(a), .result(inverse_diff));
    barrett_reduce reducer (.x(product), .r(reduced));
    mod_add forward_add (.a(old_a), .b(reduced), .result(forward_sum));
    mod_sub forward_sub (.a(old_a), .b(reduced), .result(forward_diff));

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            product <= 0; old_a <= 0; sum <= 0; inverse <= 0;
        end else if (capture) begin
            product <= multiplier_input * w;
            old_a <= a;
            sum <= inverse_sum;
            inverse <= inv;
        end
    end

    assign a_out = inverse ? sum : forward_sum;
    assign b_out = inverse ? reduced : forward_diff;
endmodule
