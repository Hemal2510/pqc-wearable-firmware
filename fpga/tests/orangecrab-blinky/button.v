// button.v -- OrangeCrab r0.2 GPIO input smoke test
// Onboard button (active-low) directly drives the green LED (active-low)
// Press button -> green LED turns ON. Release -> OFF.

module top (
    input  wire usr_btn_n,     // onboard button, active-low (0 = pressed)
    output wire led_red_n,
    output wire led_green_n,
    output wire led_blue_n
);

    assign led_green_n = usr_btn_n;  // pressed (0) -> LED on (0)
    assign led_red_n   = 1'b1;       // off
    assign led_blue_n  = 1'b1;       // off

endmodule