`include "params.vh"

// ---------------------------------------------------------------------
// mod_add
// ---------------------------------------------------------------------
// Computes (a + b) mod Q for two already-reduced coefficients in
// [0, Q-1]. Since max(a)+max(b) = 2*(Q-1) = 6656 < 2*Q = 6658, a single
// conditional subtraction is always sufficient -- no Barrett machinery
// needed here, this is much cheaper than mod_mult.
// ---------------------------------------------------------------------

module mod_add (
    input  wire [`COEFF_WIDTH-1:0] a,
    input  wire [`COEFF_WIDTH-1:0] b,
    output wire [`COEFF_WIDTH-1:0] result
);

    wire [`ADDSUB_WIDTH-1:0] sum = a + b;
    wire [`ADDSUB_WIDTH-1:0] sum_reduced = (sum >= `Q) ? (sum - `Q) : sum;

    assign result = sum_reduced[`COEFF_WIDTH-1:0];

endmodule