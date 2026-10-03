// loopback.v -- OrangeCrab PMOD/GPIO loopback smoke test
// Drives gpio_out with a slow toggle from the 48MHz clock.
// gpio_in is jumpered to gpio_out externally with a wire.
// Green LED mirrors what was actually read back on gpio_in,
// so if the loopback wire is good, LED blinks in sync with the drive.

module top (
    input  wire clk48,
    input  wire gpio_in,     // GPIO1 (pad M18) -- jumper to gpio_out
    output wire gpio_out,    // GPIO0 (pad N17) -- jumper to gpio_in
    output wire led_red_n,
    output wire led_green_n,
    output wire led_blue_n
);

    reg [24:0] counter = 25'd0;
    always @(posedge clk48) counter <= counter + 1'b1;

    assign gpio_out = counter[24];   // ~0.7s toggle period

    assign led_green_n = ~gpio_in;   // mirror the loopback signal (active-low)
    assign led_red_n    = 1'b1;
    assign led_blue_n   = 1'b1;

endmodule
