// blink.v -- OrangeCrab r0.2 (ECP5-25F) toolchain-to-silicon smoke test
// 27-bit counter off the 48 MHz onboard oscillator, top bits drive the
// RGB LED (active-low: 0 = LED segment ON, 1 = OFF).

module top (
    input  wire clk48,        // 48 MHz onboard oscillator
    output wire led_red_n,
    output wire led_green_n,
    output wire led_blue_n
);

    reg [26:0] counter = 27'd0;

    always @(posedge clk48) begin
        counter <= counter + 1'b1;
    end

    // Active-low LEDs: invert counter bits so you see something toggling.
    // ~26 million counts at 48 MHz ≈ 1.4s per top-bit toggle -> visible blink.
    assign led_red_n   = ~counter[25];
    assign led_green_n = ~counter[26];
    assign led_blue_n  = 1'b1; // off

endmodule