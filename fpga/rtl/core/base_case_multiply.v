`include "params.vh"

// ---------------------------------------------------------------------
// base_case_multiply
// ---------------------------------------------------------------------
// Implements ML-KEM's BaseCaseMultiply (FIPS 203, part of Algorithm
// "MultiplyNTTs"). After the 7-layer incomplete NTT, the 256 coefficients
// are grouped into 128 pairs. Each pair (a0,a1) represents a degree-1
// polynomial in the quotient ring Zq[X]/(X^2 - gamma), where gamma is a
// precomputed odd power of zeta specific to that pair index (see
// gamma_rom.v). Pointwise multiplication of two NTT-domain polynomials
// must therefore multiply pair-by-pair using this ring's rule rather
// than plain scalar multiplication:
//
//   c0 = a0*b0 + gamma*(a1*b1)   (mod q)
//   c1 = a0*b1 + a1*b0           (mod q)
//
// ---------------------------------------------------------------------
// mod_mult / mod_add port names confirmed against the real files:
//   mod_mult(a, b, result), mod_add(a, b, result) -- both using
//   `COEFF_WIDTH-wide ports, per params.vh.
// ---------------------------------------------------------------------

module base_case_multiply (
    input  wire [`COEFF_WIDTH-1:0] a0_i,
    input  wire [`COEFF_WIDTH-1:0] a1_i,
    input  wire [`COEFF_WIDTH-1:0] b0_i,
    input  wire [`COEFF_WIDTH-1:0] b1_i,
    input  wire [`COEFF_WIDTH-1:0] gamma_i,

    output wire [`COEFF_WIDTH-1:0] c0_o,
    output wire [`COEFF_WIDTH-1:0] c1_o
);

    // -------------------------------------------------------------
    // c0 = a0*b0 + gamma*(a1*b1)  (mod q)
    // -------------------------------------------------------------
    wire [`COEFF_WIDTH-1:0] a0b0;
    wire [`COEFF_WIDTH-1:0] a1b1;
    wire [`COEFF_WIDTH-1:0] gamma_a1b1;

    mod_mult u_mod_mult_a0b0 (
        .a      (a0_i),
        .b      (b0_i),
        .result (a0b0)
    );

    mod_mult u_mod_mult_a1b1 (
        .a      (a1_i),
        .b      (b1_i),
        .result (a1b1)
    );

    mod_mult u_mod_mult_gamma (
        .a      (a1b1),
        .b      (gamma_i),
        .result (gamma_a1b1)
    );

    mod_add u_mod_add_c0 (
        .a      (a0b0),
        .b      (gamma_a1b1),
        .result (c0_o)
    );

    // -------------------------------------------------------------
    // c1 = a0*b1 + a1*b0  (mod q)
    // -------------------------------------------------------------
    wire [`COEFF_WIDTH-1:0] a0b1;
    wire [`COEFF_WIDTH-1:0] a1b0;

    mod_mult u_mod_mult_a0b1 (
        .a      (a0_i),
        .b      (b1_i),
        .result (a0b1)
    );

    mod_mult u_mod_mult_a1b0 (
        .a      (a1_i),
        .b      (b0_i),
        .result (a1b0)
    );

    mod_add u_mod_add_c1 (
        .a      (a0b1),
        .b      (a1b0),
        .result (c1_o)
    );

endmodule