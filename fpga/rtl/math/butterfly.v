`include "params.vh"

// ---------------------------------------------------------------------
// butterfly
// ---------------------------------------------------------------------
// Single Cooley-Tukey (decimation-in-time) NTT butterfly:
//
//   b' = b * w  (mod Q)
//   a_out = a + b'  (mod Q)
//   b_out = a - b'  (mod Q)
//
// Takes two coefficients (a, b) and a twiddle factor (w), produces two
// updated coefficients. This is the fundamental repeated operation of
// the NTT -- the full 256-point transform is built from many instances
// of this same operation across 8 stages, each pass touching different
// pairs of coefficients determined by address_generator.v and
// sequenced by controller.v.
//
// w itself is supplied as an input here, not looked up internally --
// twiddle_rom.v is responsible for supplying the correct w value for
// a given stage/butterfly-index; this module only needs to know it
// received *some* value to multiply by.
//
// Purely combinational, built directly from three already-verified
// primitives (mod_mult, mod_add, mod_sub).
// ---------------------------------------------------------------------

module butterfly (
    input  wire [`COEFF_WIDTH-1:0] a,
    input  wire [`COEFF_WIDTH-1:0] b,
    input  wire [`COEFF_WIDTH-1:0] w,
    output wire [`COEFF_WIDTH-1:0] a_out,
    output wire [`COEFF_WIDTH-1:0] b_out
);

    wire [`COEFF_WIDTH-1:0] b_twiddled;

    mod_mult mult_inst (
        .a(b),
        .b(w),
        .result(b_twiddled)
    );

    mod_add add_inst (
        .a(a),
        .b(b_twiddled),
        .result(a_out)
    );

    mod_sub sub_inst (
        .a(a),
        .b(b_twiddled),
        .result(b_out)
    );

endmodule