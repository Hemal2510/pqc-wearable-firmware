`ifndef PARAMS_VH
`define PARAMS_VH

// ---------------------------------------------------------------------
// ML-KEM-768 / NTT parameters
// ---------------------------------------------------------------------
//
// Ring: Z_q[x] / (x^N + 1), q = 3329, N = 256 (fixed by ML-KEM spec).
//
// q-1 = 3328 = 2^8 x 13. The largest power-of-2 root of unity available
// mod q is therefore a primitive 256th root, NOT a primitive 512th root.
// This means x^256+1 does not split fully into 256 linear factors mod q
// -- only into 128 irreducible quadratic factors. The NTT used here is
// the "incomplete NTT" as specified by ML-KEM/FIPS 203: 7 layers (not
// 8), ending with 128 pairs of coefficients that require a base-case
// (degree-1 x degree-1) polynomial multiplication for pointwise
// multiply in NTT domain, rather than a simple scalar multiply.

`define Q            12'd3329
`define N            256
`define NTT_LAYERS   7

`define COEFF_WIDTH  12
`define PROD_WIDTH   24
`define ADDSUB_WIDTH 13

`define ADDR_WIDTH 8

// ZETA = 17 is the primitive 256th root of unity mod 3329 used by the
// ML-KEM specification (verified: 17^256 mod 3329 = 1, 17^128 mod 3329
// = 3328 = Q-1). Table: zetas[i] = ZETA^bitrev7(i) mod Q, i = 0..127.

`define TWIDDLE_ADDR_WIDTH 7
`define NUM_TWIDDLES       128

`endif // PARAMS_VH