`include "params.vh"

// ---------------------------------------------------------------------
// ntt_top  (v5)
//
// Same as v4 plus:
//   * soft reset: SPI command 0x0F resets the controller (busy/done/FSM)
//     without power-cycling the board. The SPI slave itself is never held
//     in reset by it, so the command always gets through.
//
// 1) Own power-on reset; the external `rst` pin is ignored (it is the
//    board's active-LOW reset line, which idles HIGH).
// 2) Diagnostic RGB LED on the OrangeCrab (active low outputs):
//      - before any SPI activity: BLUE blinks slowly = "design is loaded
//        and running, waiting for SPI"
//      - afterwards three STICKY flags (until the FPGA is power cycled):
//          RED   = chip select went low at least once
//          GREEN = SCLK toggled while chip select was low
//          BLUE  = MOSI was high while chip select was low
//        White (all three) means all three signals reach the FPGA.
// ---------------------------------------------------------------------
module ntt_top #(
    parameter integer GUARDED = 1,
    parameter integer POLY_SLOTS = 4,
    parameter integer HB_BIT = 24      // heartbeat speed (24 = about 1.4 blinks per second)
) (
    input  wire clk48,
    input  wire rst,        // NOT USED

    input  wire sclk,
    input  wire cs_n,
    input  wire mosi,
    output wire miso,

    output wire rgb_led0_r,
    output wire rgb_led0_g,
    output wire rgb_led0_b,

    output wire done_irq    // high while a finished result is waiting (use as an nRF interrupt)
);

    reg [1:0] clkdiv = 2'd0;
    always @(posedge clk48) clkdiv <= clkdiv + 1'b1;
    wire clk = clkdiv[1];

    reg [3:0] por_cnt = 4'd0;
    always @(posedge clk) begin
        if (por_cnt != 4'hF)
            por_cnt <= por_cnt + 1'b1;
    end
    wire rst_int = (por_cnt != 4'hF);

    wire                    ext_we;
    wire [9:0]               ext_addr;
    wire [1:0]               start_slot, poly_lhs, poly_rhs;
    wire [7:0]               poly_op;
    wire                     start_poly;
    wire [15:0]             ext_wdata;
    wire [15:0]             ext_rdata;
    wire                    start_pulse;
    wire                    done_o;
    wire                    start_inv_pulse;
    wire                    busy_o;
    wire                    soft_rst_pulse;

    // ---------------- soft reset: stretch the pulse, register it ----------------
    reg [3:0] soft_cnt = 4'd0;
    reg       soft_rst_r = 1'b0;
    always @(posedge clk) begin
        if (soft_rst_pulse)        soft_cnt <= 4'd8;
        else if (soft_cnt != 4'd0) soft_cnt <= soft_cnt - 1'b1;
        soft_rst_r <= (soft_cnt != 4'd0);
    end
    wire ctrl_rst = rst_int | (GUARDED ? soft_rst_pulse : soft_rst_r);

    wire guarded_done;
    generate if (GUARDED) begin : guarded_interface
        spi_poly #(.SLOTS(POLY_SLOTS)) spi_inst (
            .clk(clk), .rst(rst_int), .sclk(sclk), .cs_n(cs_n), .mosi(mosi), .miso(miso),
            .ext_we(ext_we), .ext_addr(ext_addr), .ext_wdata(ext_wdata), .ext_rdata(ext_rdata),
            .start_pulse(start_pulse), .start_inv_pulse(start_inv_pulse),
            .reset_pulse(soft_rst_pulse), .operation(poly_op), .dst(start_slot),
            .lhs(poly_lhs), .rhs(poly_rhs), .start_poly_pulse(start_poly),
            .busy_i(busy_o), .done_i(done_o), .done_irq(guarded_done)
        );
    end else begin : legacy_interface
        assign guarded_done = done_o;
        assign ext_addr[9:8] = 0;
        assign start_slot = 0;
        assign {start_poly, poly_op, poly_lhs, poly_rhs} = 0;
        spi_slave spi_inst (
        .clk(clk), .rst(rst_int),
        .sclk(sclk), .cs_n(cs_n), .mosi(mosi), .miso(miso),
        .ext_we(ext_we), .ext_addr(ext_addr[7:0]),
        .ext_wdata(ext_wdata), .ext_rdata(ext_rdata),
        .start_pulse(start_pulse), .start_inv_pulse(start_inv_pulse),
        .soft_rst_pulse(soft_rst_pulse),
        .busy_i(busy_o), .done_i(done_o)
        );
    end endgenerate

    controller ctrl_inst (
        .clk(clk), .rst(ctrl_rst),
        .start_i(start_pulse), .start_inv_i(start_inv_pulse), .start_slot(start_slot),
        .start_poly_i(start_poly), .poly_op(poly_op), .poly_lhs(poly_lhs), .poly_rhs(poly_rhs),
        .done_o(done_o), .busy_o(busy_o),
        .ext_we(ext_we), .ext_addr(ext_addr),
        .ext_wdata(ext_wdata), .ext_rdata(ext_rdata)
    );

    assign done_irq = guarded_done;

    // ---------------- diagnostics ----------------
    reg [1:0] d_cs   = 2'b11;
    reg [1:0] d_sclk = 2'b00;
    reg [1:0] d_mosi = 2'b00;
    always @(posedge clk48) begin
        d_cs   <= {d_cs[0],   cs_n};
        d_sclk <= {d_sclk[0], sclk};
        d_mosi <= {d_mosi[0], mosi};
    end

    reg seen_cs = 1'b0, seen_sclk = 1'b0, seen_mosi = 1'b0;
    always @(posedge clk48) begin
        if (!d_cs[1])                  seen_cs   <= 1'b1;
        if (!d_cs[1] &&  d_sclk[1])    seen_sclk <= 1'b1;
        if (!d_cs[1] &&  d_mosi[1])    seen_mosi <= 1'b1;
    end

    reg [25:0] hb = 26'd0;
    always @(posedge clk48) hb <= hb + 1'b1;

    wire any_seen = seen_cs | seen_sclk | seen_mosi;
    wire r_on = seen_cs;
    wire g_on = seen_sclk;
    wire b_on = any_seen ? seen_mosi : hb[HB_BIT];

    assign rgb_led0_r = ~r_on;
    assign rgb_led0_g = ~g_on;
    assign rgb_led0_b = ~b_on;

endmodule