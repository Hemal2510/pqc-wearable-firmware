`include "params.vh"

// ---------------------------------------------------------------------
// butterfly  (v4: forward + inverse)
//   inv = 0  forward, Cooley-Tukey :  t = b*w ;  a_out = a + t ;  b_out = a - t
//   inv = 1  inverse, Gentleman-Sande (FIPS 203 Algorithm 10):
//                                     a_out = a + b ;  b_out = (b - a) * w
// One multiplier is shared; the two modes use separate add/sub units so
// there is no combinational loop.
// ---------------------------------------------------------------------
module butterfly (
    input  wire [`COEFF_WIDTH-1:0] a,
    input  wire [`COEFF_WIDTH-1:0] b,
    input  wire [`COEFF_WIDTH-1:0] w,
    input  wire                    inv,
    output wire [`COEFF_WIDTH-1:0] a_out,
    output wire [`COEFF_WIDTH-1:0] b_out
);
    // inverse-mode helpers
    wire [`COEFF_WIDTH-1:0] inv_sum, inv_diff;
    mod_add add_inv (.a(a), .b(b), .result(inv_sum));
    mod_sub sub_inv (.a(b), .b(a), .result(inv_diff));

    // shared multiplier: forward multiplies b, inverse multiplies (b - a)
    wire [`COEFF_WIDTH-1:0] mult_in = inv ? inv_diff : b;
    wire [`COEFF_WIDTH-1:0] t;
    mod_mult mult_inst (.a(mult_in), .b(w), .result(t));

    // forward-mode outputs
    wire [`COEFF_WIDTH-1:0] fwd_sum, fwd_diff;
    mod_add add_fwd (.a(a), .b(t), .result(fwd_sum));
    mod_sub sub_fwd (.a(a), .b(t), .result(fwd_diff));

    assign a_out = inv ? inv_sum : fwd_sum;
    assign b_out = inv ? t       : fwd_diff;
endmodule
