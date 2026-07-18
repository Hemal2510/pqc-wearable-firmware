`include "params.vh"

// ---------------------------------------------------------------------
// ntt_top
// ---------------------------------------------------------------------
// Top-level synthesizable wrapper: ties spi_slave (interface/) to
// controller (control/, the verified forward-NTT engine) via the
// ext_we/ext_addr/ext_wdata/ext_rdata + start_i/done_o handshake.
// This is the module that gets instantiated in the actual OrangeCrab
// bitstream, with clk/rst/SPI pins mapped to physical pads via the
// constraints file.
// ---------------------------------------------------------------------

module ntt_top (
    input  wire clk,
    input  wire rst,

    input  wire sclk,
    input  wire cs_n,
    input  wire mosi,
    output wire miso
);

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