`include "params.vh"

// ---------------------------------------------------------------------
// barrett_reduce
// ---------------------------------------------------------------------
// Computes r = x mod Q using Barrett reduction (no hardware divider).
//
// Algorithm:
//   m = floor(2^K / Q)              -- precomputed constant, fixed for Q=3329
//   t = (x * m) >> K                -- quotient estimate
//   r = x - t*Q                     -- remainder estimate
//   if (r >= Q) r = r - Q           -- correction pass 1
//   if (r >= Q) r = r - Q           -- correction pass 2
//
// Purely combinational: no clock, output settles after propagation delay.
// This is the starting implementation; pipelining can be added later if
// timing closure at higher clock frequencies requires it.
// ---------------------------------------------------------------------

module barrett_reduce (
    input  wire [`PROD_WIDTH-1:0]  x,
    output wire [`COEFF_WIDTH-1:0] r
);

    // m = floor(2^24 / 3329) = 5039, fits in 13 bits
    localparam [12:0] M = 13'd5039;
    localparam K = 24;

    wire [36:0] xm_full = x * M;
    wire [12:0] t        = xm_full[36:K];

    wire [24:0] tQ = t * `Q;
    wire [24:0] r0 = x - tQ;

    wire [24:0] r1 = (r0 >= `Q) ? (r0 - `Q) : r0;
    wire [24:0] r2 = (r1 >= `Q) ? (r1 - `Q) : r1;

    assign r = r2[`COEFF_WIDTH-1:0];

endmodule