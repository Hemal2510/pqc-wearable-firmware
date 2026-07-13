`ifndef PARAMS_VH
`define PARAMS_VH

// ---------------------------------------------------------------------
// ML-KEM-768 / NTT parameters
// ---------------------------------------------------------------------
// Ring: Z_q[x] / (x^N + 1), q=3329, N=256 (fixed by ML-KEM spec)
// q is prime and satisfies q ≡ 1 (mod 2N), guaranteeing the primitive
// 2N-th root of unity needed for NTT in this negacyclic ring.

`define Q            12'd3329
`define N            256
`define LOG2N        8

// Bit widths
`define COEFF_WIDTH  12
`define PROD_WIDTH   24
`define ADDSUB_WIDTH 13

// Memory addressing
`define ADDR_WIDTH          8
`define TWIDDLE_ADDR_WIDTH  8

`endif // PARAMS_VH