`include "params.vh"

// Barrett reduction for every unsigned 24-bit input. Since
// 2^24 = 5039 * 3329 + 2385, the approximate quotient is never greater
// than the exact quotient and is at most one below it. The resulting
// remainder is in [0, 2*q), so its low 13 bits are exact and one
// conditional subtraction suffices.
module barrett_reduce (
    input  wire [`PROD_WIDTH-1:0]  x,
    output wire [`COEFF_WIDTH-1:0] r
);

    // m = floor(2^24 / 3329) = 5039, fits in 13 bits
    localparam [12:0] M = 13'd5039;
    localparam K = 24;

    wire [36:0] xm_full = x * M;
    wire [12:0] t        = xm_full[36:K];

    wire [12:0] tQ_low = t * `Q;
    wire [12:0] candidate = x[12:0] - tQ_low;
    wire [12:0] canonical = candidate >= `Q ? candidate - `Q : candidate;

    assign r = canonical[`COEFF_WIDTH-1:0];

endmodule