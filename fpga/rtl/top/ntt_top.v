`include "params.vh"

module ntt_top (
    input  wire clk48,
    input  wire rst,

    input  wire sclk,
    input  wire cs_n,
    input  wire mosi,
    output wire miso
);

    reg [1:0] clkdiv = 2'd0;
    always @(posedge clk48) clkdiv <= clkdiv + 1'b1;
    wire clk = clkdiv[1];

    wire                    ext_we;
    wire [`ADDR_WIDTH-1:0]  ext_addr;
    wire [15:0]             ext_wdata;
    wire [15:0]             ext_rdata;
    wire                    start_pulse;
    wire                    done_o;

    spi_slave spi_inst (
        .clk(clk), .rst(rst),
        .sclk(sclk), .cs_n(cs_n), .mosi(mosi), .miso(miso),
        .ext_we(ext_we), .ext_addr(ext_addr),
        .ext_wdata(ext_wdata), .ext_rdata(ext_rdata),
        .start_pulse(start_pulse), .done_i(done_o)
    );

    controller ctrl_inst (
        .clk(clk), .rst(rst),
        .start_i(start_pulse), .done_o(done_o),
        .ext_we(ext_we), .ext_addr(ext_addr),
        .ext_wdata(ext_wdata), .ext_rdata(ext_rdata)
    );

endmodule
