module top (
    input  wire clk48,
    input  wire gpio_in,
    output wire gpio_out,
    output wire led_red_n,
    output wire led_green_n,
    output wire led_blue_n
);
    reg [24:0] counter = 25'd0;
    always @(posedge clk48) counter <= counter + 1'b1;
    assign gpio_out = counter[24];
    assign led_green_n = ~gpio_in;
    assign led_red_n    = 1'b1;
    assign led_blue_n   = 1'b1;
endmodule
