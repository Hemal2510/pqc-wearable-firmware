`include "params.vh"

// OrangeCrab top. Board clock is 48 MHz. The default image derives a
// 12 MHz shared SPI/compute clock; the staged candidate can use 24 MHz.
// The board reset asserts asynchronously and releases in the fabric domain.
module ntt_top #(
    parameter integer GUARDED = 1,
    parameter integer POLY_SLOTS = 4,
    parameter integer CLK_DIV_BIT = 1,
    parameter integer PIPELINED = 0,
    parameter integer MATRIX = 0,
    parameter integer FULL = 0,
    parameter integer HB_BIT = 24      // heartbeat speed (24 = about 1.4 blinks per second)
) (
    input  wire clk48,
    input  wire rst,        // active low on OrangeCrab

    input  wire sclk,
    input  wire cs_n,
    input  wire mosi,
    output wire miso,

    output wire rgb_led0_r,
    output wire rgb_led0_g,
    output wire rgb_led0_b,

    output wire done_irq,   // high while a finished result is waiting
    output wire busy_trace  // FPGA controller active, for a logic analyzer
);

    reg [1:0] clkdiv = 2'd0;
    always @(posedge clk48) clkdiv <= clkdiv + 1'b1;
    wire clk = clkdiv[CLK_DIV_BIT];

    reg [3:0] por_cnt = 4'd0;
    always @(posedge clk) begin
        if (por_cnt != 4'hF)
            por_cnt <= por_cnt + 1'b1;
    end
    (* async_reg = "true" *) reg [1:0] reset_release = 2'b11;
    always @(posedge clk or negedge rst) begin
        if (!rst)
            reset_release <= 2'b11;
        else
            reset_release <= {reset_release[0], 1'b0};
    end
    wire rst_int = (por_cnt != 4'hF) || reset_release[1];

    wire                    ext_we;
    localparam SLOT_BITS = MATRIX ? 5 : 2;
    localparam SLOTS = MATRIX ? 19 : POLY_SLOTS;
    wire [SLOT_BITS+7:0]     ext_addr;
    wire [SLOT_BITS-1:0]     start_slot, poly_lhs, poly_rhs;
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

    wire start_matrix, matrix_busy, matrix_done, matrix_launch;
    wire kem_start, kem_busy, kem_done, kem_matrix_start, kem_poly_use, kem_poly_we;
    wire [12:0] kem_poly_addr;
    wire [15:0] kem_poly_data;
    wire [255:0] kem_message, public_hash;
    wire [10:0] response_addr;
    wire [7:0] response_data;
    wire [7:0] matrix_op;
    wire [4:0] matrix_dst, matrix_lhs, matrix_rhs;
    wire job_busy = matrix_busy || busy_o;
    wire job_done = matrix_busy || matrix_done ? matrix_done : done_o;
    generate if (MATRIX) begin : matrix_job
        matrix_sequence sequence_inst (
            .clk(clk), .rst(ctrl_rst), .start(start_matrix || kem_matrix_start), .core_busy(busy_o),
            .core_done(done_o), .busy(matrix_busy), .done(matrix_done),
            .launch(matrix_launch), .op(matrix_op), .dst(matrix_dst),
            .lhs(matrix_lhs), .rhs(matrix_rhs)
        );
    end else begin : no_matrix_job
        assign {matrix_busy, matrix_done, matrix_launch, matrix_op,
                matrix_dst, matrix_lhs, matrix_rhs} = 0;
    end endgenerate

    generate if (FULL) begin : full_encapsulation
        warm_encap engine (
            .clk(clk), .rst(ctrl_rst), .start(kem_start), .message(kem_message),
            .public_hash(public_hash), .matrix_done(matrix_done), .start_matrix(kem_matrix_start),
            .busy(kem_busy), .done(kem_done), .poly_use(kem_poly_use), .poly_we(kem_poly_we),
            .poly_addr(kem_poly_addr), .poly_data(kem_poly_data), .poly_read(ext_rdata),
            .response_addr(response_addr), .response_data(response_data)
        );
    end else begin : no_full_encapsulation
        assign {kem_busy, kem_done, kem_matrix_start, kem_poly_use, kem_poly_we,
                kem_poly_addr, kem_poly_data, response_data} = 0;
    end endgenerate

    wire guarded_done, miso_data;
    assign miso = cs_n ? 1'bz : miso_data;
    generate if (GUARDED) begin : guarded_interface
        spi_poly #(.SLOTS(SLOTS), .FAST_CLOCK(CLK_DIV_BIT == 0),
                   .MATRIX(MATRIX), .FULL(FULL), .SLOT_BITS(SLOT_BITS)) spi_inst (
            .clk(clk), .rst(rst_int), .sclk(sclk), .cs_n(cs_n), .mosi(mosi), .miso(miso_data),
            .ext_we(ext_we), .ext_addr(ext_addr), .ext_wdata(ext_wdata), .ext_rdata(ext_rdata),
            .start_pulse(start_pulse), .start_inv_pulse(start_inv_pulse),
            .reset_pulse(soft_rst_pulse), .operation(poly_op), .dst(start_slot),
            .lhs(poly_lhs), .rhs(poly_rhs), .start_poly_pulse(start_poly),
            .start_matrix_pulse(start_matrix),
            .kem_busy(kem_busy), .kem_done(kem_done), .kem_start(kem_start),
            .kem_message(kem_message), .public_hash(public_hash),
            .response_addr(response_addr), .response_data(response_data),
            .busy_i(job_busy), .done_i(job_done), .done_irq(guarded_done)
        );
    end else begin : legacy_interface
        assign guarded_done = done_o;
        assign ext_addr[9:8] = 0;
        assign start_slot = 0;
        assign {start_poly, start_matrix, poly_op, poly_lhs, poly_rhs} = 0;
        assign {kem_start, kem_message, public_hash, response_addr} = 0;
        spi_slave spi_inst (
        .clk(clk), .rst(rst_int),
        .sclk(sclk), .cs_n(cs_n), .mosi(mosi), .miso(miso_data),
        .ext_we(ext_we), .ext_addr(ext_addr[7:0]),
        .ext_wdata(ext_wdata), .ext_rdata(ext_rdata),
        .start_pulse(start_pulse), .start_inv_pulse(start_inv_pulse),
        .soft_rst_pulse(soft_rst_pulse),
        .busy_i(busy_o), .done_i(done_o)
        );
    end endgenerate

    controller #(.PIPELINED(PIPELINED), .SLOT_BITS(SLOT_BITS), .SLOTS(SLOTS)) ctrl_inst (
        .clk(clk), .rst(ctrl_rst),
        .start_i(start_pulse || (matrix_launch && matrix_op == 1)),
        .start_inv_i(start_inv_pulse || (matrix_launch && matrix_op == 2)),
        .start_slot(matrix_busy ? matrix_dst[SLOT_BITS-1:0] : start_slot),
        .start_poly_i(start_poly || (matrix_launch && matrix_op >= 3)),
        .poly_op(matrix_busy ? matrix_op : poly_op),
        .poly_lhs(matrix_busy ? matrix_lhs[SLOT_BITS-1:0] : poly_lhs),
        .poly_rhs(matrix_busy ? matrix_rhs[SLOT_BITS-1:0] : poly_rhs),
        .done_o(done_o), .busy_o(busy_o),
        .ext_we(kem_poly_use ? kem_poly_we : ext_we),
        .ext_addr(kem_poly_use ? kem_poly_addr[SLOT_BITS+7:0] : ext_addr),
        .ext_wdata(kem_poly_use ? kem_poly_data : ext_wdata), .ext_rdata(ext_rdata)
    );

    assign done_irq = guarded_done;
    assign busy_trace = job_busy || kem_busy;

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
