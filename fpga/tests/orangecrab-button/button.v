module top (
    input  wire usr_btn_n,
    output wire led_red_n,
    output wire led_green_n,
    output wire led_blue_n
);
    assign led_green_n = usr_btn_n;
    assign led_red_n   = 1'b1;
    assign led_blue_n  = 1'b1;
endmodule
