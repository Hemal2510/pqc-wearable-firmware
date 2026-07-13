`include "params.vh"

// ---------------------------------------------------------------------
// mod_sub
// ---------------------------------------------------------------------
// Computes (a - b) mod Q for two already-reduced coefficients in
// [0, Q-1]. Plain unsigned subtraction wraps incorrectly when a < b
// (two's-complement wraparound within a fixed width is not the same as
// modular wraparound mod Q), so we explicitly compare first and add Q
// before subtracting when needed: (a - b) mod Q = a - b if a >= b,
// else a + Q - b.
// ---------------------------------------------------------------------

module mod_sub (
    input  wire [`COEFF_WIDTH-1:0] a,
    input  wire [`COEFF_WIDTH-1:0] b,
    output wire [`COEFF_WIDTH-1:0] result
);

    wire a_lt_b = (a < b);
    wire [`ADDSUB_WIDTH-1:0] diff = a_lt_b ? (a + `Q - b) : (a - b);

    assign result = diff[`COEFF_WIDTH-1:0];

endmodule