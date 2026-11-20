`include "params.vh"

// ---------------------------------------------------------------------
// spi_slave  (v5)
//
// What changed against v4 and why
//  1. MISO is driven "early": the next bit is put on MISO right after the
//     master's RISING edge was seen, not after the falling edge. v4 waited
//     for the falling edge, so every response had only half an SCLK period
//     (T/2) to be prepared; that is why READ_COEFF died at 1 MHz.
//     Now the budget is a full period (T), and bursts have a dummy byte
//     (8 periods) in front of the first data byte.
//  2. Whole frame state is cleared every time CS is high. A frame that is
//     aborted at ANY bit position can no longer leave the slave (or a
//     half-written word) behind.
//  3. New commands (old ones 0x01..0x05 behave exactly as before):
//        0x06 BURST_WRITE : [06][addr][hi][lo][hi][lo]...   auto-increment
//        0x07 BURST_READ  : [07][addr][dummy][hi][lo]...    auto-increment
//        0x08 STATUS_FAST : [08][dummy][status]
//        0x0F SOFT_RESET  : [0F]   resets the controller (not this module)
//  4. Reads are prefetched one word ahead, so a burst read streams without
//     waiting for the RAM.
// ---------------------------------------------------------------------
module spi_slave #(
    parameter integer RD_LAT = 4        // clk cycles to wait for ext_rdata after ext_addr changes
) (
    input  wire clk,
    input  wire rst,

    input  wire sclk,
    input  wire cs_n,
    input  wire mosi,
    output wire miso,

    output reg                    ext_we,
    output reg  [`ADDR_WIDTH-1:0] ext_addr,
    output reg  [15:0]            ext_wdata,
    input  wire [15:0]            ext_rdata,

    output reg  start_pulse,
    output reg  start_inv_pulse,
    output reg  soft_rst_pulse,
    input  wire busy_i,
    input  wire done_i
);

    // ---------------- input synchronisers ----------------
    reg [1:0] sclk_sync, cs_sync, mosi_sync;
    always @(posedge clk or posedge rst) begin
        if (rst) begin
            sclk_sync <= 2'b00;
            cs_sync   <= 2'b11;
            mosi_sync <= 2'b00;
        end else begin
            sclk_sync <= {sclk_sync[0], sclk};
            cs_sync   <= {cs_sync[0],   cs_n};
            mosi_sync <= {mosi_sync[0], mosi};
        end
    end

    wire sclk_s = sclk_sync[1];
    wire cs_s   = cs_sync[1];            // 1 = not selected
    wire mosi_s = mosi_sync[1];

    reg sclk_prev;
    always @(posedge clk or posedge rst) begin
        if (rst) sclk_prev <= 1'b0;
        else     sclk_prev <= sclk_s;
    end

    wire bit_edge = ~cs_s & sclk_s & ~sclk_prev;     // one master rising edge (a bit was sampled)

    // ---------------- byte receiver ----------------
    reg [6:0] rx_sh;
    reg [2:0] bit_cnt;
    wire [7:0] rx_now  = {rx_sh, mosi_s};            // complete byte, valid on the 8th edge
    wire       byte_end = bit_edge & (bit_cnt == 3'd7);

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            rx_sh   <= 7'd0;
            bit_cnt <= 3'd0;
        end else if (cs_s) begin
            bit_cnt <= 3'd0;
        end else if (bit_edge) begin
            rx_sh   <= {rx_sh[5:0], mosi_s};
            bit_cnt <= bit_cnt + 1'b1;               // wraps 7 -> 0
        end
    end

    // ---------------- frame state ----------------
    localparam [3:0] S_CMD      = 4'd0,
                     S_W_ADDR   = 4'd1,
                     S_W_HI     = 4'd2,
                     S_W_LO     = 4'd3,
                     S_R_ADDR   = 4'd4,
                     S_BR_DUMMY = 4'd5,
                     S_R_HI     = 4'd6,
                     S_R_LO     = 4'd7,
                     S_ST_RESP  = 4'd8,
                     S_SF_DUMMY = 4'd9,
                     S_SF_RESP  = 4'd10;

    localparam [7:0] CMD_WRITE        = 8'h01,
                     CMD_READ         = 8'h02,
                     CMD_START        = 8'h03,
                     CMD_STATUS       = 8'h04,
                     CMD_START_INV    = 8'h05,
                     CMD_BURST_WRITE  = 8'h06,
                     CMD_BURST_READ   = 8'h07,
                     CMD_STATUS_FAST  = 8'h08,
                     CMD_SOFT_RESET   = 8'h0F;

    reg [3:0]              st;
    reg                    burst;
    reg [`ADDR_WIDTH-1:0]  addr_r;       // write pointer, or address of the word being fetched
    reg [7:0]              wr_hi;
    reg [15:0]             word_a;       // result of the latest RAM fetch
    reg [15:0]             word_cur;     // word currently being sent
    reg [7:0]              rd_lo;        // legacy read: low byte
    reg [2:0]              fetch_cnt;
    reg                    fetching;
    reg                    pend_tx;      // legacy read: load the high byte into tx_sh when the fetch ends
    reg [7:0]              tx_sh;

    assign miso = tx_sh[7];

    wire [7:0] status_now = {5'b0, 1'b0 /*error*/, busy_i, done_i};

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            st <= S_CMD;  burst <= 1'b0;  addr_r <= {`ADDR_WIDTH{1'b0}};
            wr_hi <= 8'd0;  word_a <= 16'd0;  word_cur <= 16'd0;  rd_lo <= 8'd0;
            fetch_cnt <= 3'd0;  fetching <= 1'b0;  pend_tx <= 1'b0;  tx_sh <= 8'd0;
            ext_we <= 1'b0;  ext_addr <= {`ADDR_WIDTH{1'b0}};  ext_wdata <= 16'd0;
            start_pulse <= 1'b0;  start_inv_pulse <= 1'b0;  soft_rst_pulse <= 1'b0;
        end else begin
            ext_we          <= 1'b0;
            start_pulse     <= 1'b0;
            start_inv_pulse <= 1'b0;
            soft_rst_pulse  <= 1'b0;

            // ---- RAM fetch engine: wait RD_LAT cycles, then take ext_rdata ----
            if (fetching) begin
                if (fetch_cnt == RD_LAT) begin
                    fetching <= 1'b0;
                    word_a   <= ext_rdata;
                    if (pend_tx) begin
                        pend_tx <= 1'b0;
                        tx_sh   <= ext_rdata[15:8];
                        rd_lo   <= ext_rdata[7:0];
                    end
                end else begin
                    fetch_cnt <= fetch_cnt + 1'b1;
                end
            end

            if (cs_s) begin
                // not selected: forget the whole frame (this is the abort safety)
                st       <= S_CMD;
                burst    <= 1'b0;
                fetching <= 1'b0;
                pend_tx  <= 1'b0;
                tx_sh    <= 8'd0;
            end else begin
                // every master rising edge: present the next bit
                if (bit_edge && !byte_end)
                    tx_sh <= {tx_sh[6:0], 1'b0};

                if (byte_end) begin
                    tx_sh <= 8'd0;                    // default content of the next byte
                    case (st)

                        S_CMD: begin
                            case (rx_now)
                                CMD_WRITE:       begin st <= S_W_ADDR; burst <= 1'b0; end
                                CMD_BURST_WRITE: begin st <= S_W_ADDR; burst <= 1'b1; end
                                CMD_READ:        begin st <= S_R_ADDR; burst <= 1'b0; end
                                CMD_BURST_READ:  begin st <= S_R_ADDR; burst <= 1'b1; end
                                CMD_START:       start_pulse     <= 1'b1;
                                CMD_START_INV:   start_inv_pulse <= 1'b1;
                                CMD_SOFT_RESET:  soft_rst_pulse  <= 1'b1;
                                CMD_STATUS: begin
                                    tx_sh <= status_now;      // answer is the very next byte
                                    st    <= S_ST_RESP;
                                end
                                CMD_STATUS_FAST: st <= S_SF_DUMMY;
                                default: ;
                            endcase
                        end

                        // ---- write path (single and burst) ----
                        S_W_ADDR: begin
                            addr_r <= rx_now[`ADDR_WIDTH-1:0];
                            st     <= S_W_HI;
                        end
                        S_W_HI: begin
                            wr_hi <= rx_now;
                            st    <= S_W_LO;
                        end
                        S_W_LO: begin
                            ext_addr  <= addr_r;
                            ext_wdata <= {wr_hi, rx_now};
                            ext_we    <= 1'b1;
                            addr_r    <= addr_r + 1'b1;
                            st        <= burst ? S_W_HI : S_CMD;
                        end

                        // ---- read path (single and burst) ----
                        S_R_ADDR: begin
                            ext_addr  <= rx_now[`ADDR_WIDTH-1:0];
                            addr_r    <= rx_now[`ADDR_WIDTH-1:0];
                            fetching  <= 1'b1;
                            fetch_cnt <= 3'd0;
                            if (burst) begin
                                st <= S_BR_DUMMY;
                            end else begin
                                pend_tx <= 1'b1;          // high byte follows as soon as the RAM answers
                                st      <= S_R_HI;
                            end
                        end
                        S_BR_DUMMY: begin                 // first data byte starts now
                            tx_sh     <= word_a[15:8];
                            word_cur  <= word_a;
                            ext_addr  <= addr_r + 1'b1;   // prefetch the next word
                            addr_r    <= addr_r + 1'b1;
                            fetching  <= 1'b1;
                            fetch_cnt <= 3'd0;
                            st        <= S_R_HI;
                        end
                        S_R_HI: begin
                            tx_sh <= burst ? word_cur[7:0] : rd_lo;
                            st    <= S_R_LO;
                        end
                        S_R_LO: begin
                            if (burst) begin
                                tx_sh     <= word_a[15:8];
                                word_cur  <= word_a;
                                ext_addr  <= addr_r + 1'b1;
                                addr_r    <= addr_r + 1'b1;
                                fetching  <= 1'b1;
                                fetch_cnt <= 3'd0;
                                st        <= S_R_HI;
                            end else begin
                                st <= S_CMD;
                            end
                        end

                        // ---- status ----
                        S_ST_RESP:  st <= S_CMD;
                        S_SF_DUMMY: begin
                            tx_sh <= status_now;
                            st    <= S_SF_RESP;
                        end
                        S_SF_RESP:  st <= S_CMD;

                        default: st <= S_CMD;
                    endcase
                end
            end
        end
    end

endmodule