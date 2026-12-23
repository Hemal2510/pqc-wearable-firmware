`include "params.vh"

// Same base-case expression as base_case_multiply, with registered
// products and residues between the two dependent multiplications.
module base_case_staged (
    input wire clk, rst, capture, reduce_terms, capture_gamma,
    input wire [11:0] a0, a1, b0, b1, gamma,
    output wire [11:0] c0, c1
);
    reg [23:0] p00, p11, p01, p10, p_gamma;
    reg [11:0] r00, r11, r01, r10, factor;
    wire [11:0] m00, m11, m01, m10, m_gamma;

    barrett_reduce reduce00 (.x(p00), .r(m00));
    barrett_reduce reduce11 (.x(p11), .r(m11));
    barrett_reduce reduce01 (.x(p01), .r(m01));
    barrett_reduce reduce10 (.x(p10), .r(m10));
    barrett_reduce reduce_gamma (.x(p_gamma), .r(m_gamma));
    mod_add add0 (.a(r00), .b(m_gamma), .result(c0));
    mod_add add1 (.a(r01), .b(r10), .result(c1));

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            p00 <= 0; p11 <= 0; p01 <= 0; p10 <= 0; p_gamma <= 0;
            r00 <= 0; r11 <= 0; r01 <= 0; r10 <= 0; factor <= 0;
        end else begin
            if (capture) begin
                p00 <= a0 * b0; p11 <= a1 * b1;
                p01 <= a0 * b1; p10 <= a1 * b0;
                factor <= gamma;
            end
            if (reduce_terms) begin
                r00 <= m00; r11 <= m11; r01 <= m01; r10 <= m10;
            end
            if (capture_gamma)
                p_gamma <= r11 * factor;
        end
    end
endmodule
