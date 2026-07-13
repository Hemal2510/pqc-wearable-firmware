`include "params.vh"

// ---------------------------------------------------------------------
// mod_mult
// ---------------------------------------------------------------------
// Computes (a * b) mod Q, where a and b are already-reduced coefficients
// in [0, Q-1]. This is a thin wrapper: the multiply produces a 24-bit
// unreduced product, which is handed directly to barrett_reduce (already
// verified correct against 410 golden vectors).
//
// On the OrangeCrab ECP5, this 12x12 multiply should map onto a
// MULT18X18D hardware multiplier block rather than being built out of
// raw LUTs -- yosys infers this automatically from the `*` operator when
// synthesizing for ECP5 (synth_ecp5), same as we saw happen implicitly
// inside barrett_reduce's internal multiplies during the blinky-toolchain
// validation run.
// ---------------------------------------------------------------------

module mod_mult (
    input  wire [`COEFF_WIDTH-1:0] a,
    input  wire [`COEFF_WIDTH-1:0] b,
    output wire [`COEFF_WIDTH-1:0] result
);

    wire [`PROD_WIDTH-1:0] product = a * b;

    barrett_reduce reducer (
        .x(product),
        .r(result)
    );

endmodule