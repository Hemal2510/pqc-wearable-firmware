`include "params.vh"

// ---------------------------------------------------------------------
// spi_slave
// ---------------------------------------------------------------------
// SPI Mode 0 (CPOL=0, CPHA=0), MSB-first, CS-framed slave. Frequency-
// independent: all logic runs on the system clock; sclk/cs_n/mosi are
// synchronized in and edge-detected, so any SPI clock well below the
// system clock works without RTL changes.
//
// Command protocol (first byte after CS falls = command):
//   0x01 WRITE_COEFF : + addr(1B) + wdata_hi(1B) + wdata_lo(1B)
//   0x02 READ_COEFF  : + addr(1B) -> slave shifts out rdata_hi, rdata_lo
//   0x03 START       : (no payload) -> pulses start_pulse for 1 clk
//   0x04 READ_STATUS : (no payload) -> slave shifts out 1 status byte
//                      {5'b0, error, busy, done}  (bit0=done,bit1=busy,bit2=error)
//
// FIX #2 (this version): the previous version transitioned state_r from
// S_R_WAIT -> S_R_SHIFT after only ONE system clock cycle (as soon as
// read data settled), then loaded read_lo_r into shift_out_r as soon as
// state_r != state_prev_r -- i.e. also just one system clock later. But
// shifting the HI byte out over SPI takes 8 sclk_falling edges, which at
// a real SPI clock rate is many, many system clock cycles. So the LO
// byte was clobbering shift_out_r almost immediately, before the HI
// byte had actually finished shifting out bit by bit over MISO. That
// produced exactly the observed corruption pattern: got == (expected &
// 0xFF) << 8, i.e. the low byte ended up in the high position and zeros
// filled the rest.
//
// FIX: added out_bit_cnt_r, an 8-bit output-side bit counter mirroring
// the input-side bit_cnt_r. shift_out_r's next byte (lo byte, or return
// to idle) is only loaded/advanced after 8 real sclk_falling edges have
// elapsed for the current byte -- not after a single system clock.
// ---------------------------------------------------------------------

module spi_slave (
    input  wire clk,
    input  wire rst,

    input  wire sclk,
    input  wire cs_n,
    input  wire mosi,
    output reg  miso,

    output reg                    ext_we,
    output reg  [`ADDR_WIDTH-1:0] ext_addr,
    output reg  [15:0]            ext_wdata,
    input  wire [15:0]            ext_rdata,

    output reg  start_pulse,
    input  wire done_i
);

    // -----------------------------------------------------------------
    // Synchronizers (2-flop each) for async inputs
    // -----------------------------------------------------------------
    reg [1:0] sclk_sync, cs_n_sync, mosi_sync;
    always @(posedge clk or posedge rst) begin
        if (rst) begin
            sclk_sync <= 2'b00;
            cs_n_sync <= 2'b11;
            mosi_sync <= 2'b00;
        end else begin
            sclk_sync <= {sclk_sync[0], sclk};
            cs_n_sync <= {cs_n_sync[0], cs_n};
            mosi_sync <= {mosi_sync[0], mosi};
        end
    end

    wire sclk_s = sclk_sync[1];
    wire cs_n_s = cs_n_sync[1];
    wire mosi_s = mosi_sync[1];

    reg sclk_prev;
    always @(posedge clk or posedge rst) begin
        if (rst) sclk_prev <= 1'b0;
        else     sclk_prev <= sclk_s;
    end

    wire sclk_rising  = sclk_s && !sclk_prev;
    wire sclk_falling = !sclk_s && sclk_prev;

    // -----------------------------------------------------------------
    // Input shift register
    // -----------------------------------------------------------------
    reg [7:0] shift_in_r;
    reg [2:0] bit_cnt_r;      // 0..7
    reg       byte_done_r;    // one-cycle pulse when 8th bit sampled

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            shift_in_r  <= 8'd0;
            bit_cnt_r   <= 3'd0;
            byte_done_r <= 1'b0;
        end else begin
            byte_done_r <= 1'b0;
            if (cs_n_s) begin
                bit_cnt_r <= 3'd0;   // CS high resets bit alignment
            end else if (sclk_rising) begin
                shift_in_r <= {shift_in_r[6:0], mosi_s};
                if (bit_cnt_r == 3'd7) begin
                    bit_cnt_r   <= 3'd0;
                    byte_done_r <= 1'b1;
                end else begin
                    bit_cnt_r <= bit_cnt_r + 1'b1;
                end
            end
        end
    end

    // -----------------------------------------------------------------
    // Command-level FSM states
    // -----------------------------------------------------------------
    localparam CMD_WRITE_COEFF  = 8'h01;
    localparam CMD_READ_COEFF   = 8'h02;
    localparam CMD_START        = 8'h03;
    localparam CMD_READ_STATUS  = 8'h04;

    localparam S_CMD        = 3'd0;
    localparam S_W_ADDR     = 3'd1;
    localparam S_W_DHI      = 3'd2;
    localparam S_W_DLO      = 3'd3;
    localparam S_R_ADDR     = 3'd4;
    localparam S_R_WAIT     = 3'd5;
    localparam S_R_SHIFT    = 3'd6;
    localparam S_STATUS     = 3'd7;

    reg [2:0] state_r;
    reg [7:0] addr_byte_r;
    reg [7:0] wdata_hi_r;
    reg       busy_r;

    reg [2:0] state_prev_r;
    always @(posedge clk or posedge rst) begin
        if (rst) state_prev_r <= S_CMD;
        else     state_prev_r <= state_r;
    end

    // -----------------------------------------------------------------
    // Response data holding registers -- loaded via UNGATED logic
    // (runs every system clock, independent of byte_done_r), so data is
    // always ready long before the master needs it.
    // -----------------------------------------------------------------
    reg [7:0] read_hi_r, read_lo_r;
    reg [2:0] settle_cnt_r;
    reg       read_data_ready_r;

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            settle_cnt_r      <= 3'd0;
            read_data_ready_r <= 1'b0;
            read_hi_r         <= 8'd0;
            read_lo_r         <= 8'd0;
        end else if (state_r == S_R_WAIT) begin
            if (settle_cnt_r < 3'd3) begin
                settle_cnt_r <= settle_cnt_r + 1'b1;
            end else begin
                read_hi_r         <= ext_rdata[15:8];
                read_lo_r         <= ext_rdata[7:0];
                read_data_ready_r <= 1'b1;
            end
        end else begin
            settle_cnt_r      <= 3'd0;
            read_data_ready_r <= 1'b0;
        end
    end

    reg read_data_ready_prev_r;
    always @(posedge clk or posedge rst) begin
        if (rst) read_data_ready_prev_r <= 1'b0;
        else     read_data_ready_prev_r <= read_data_ready_r;
    end
    wire load_hi_pulse = read_data_ready_r && !read_data_ready_prev_r && (state_r == S_R_WAIT);

    // -----------------------------------------------------------------
    // Output-side bit counter. Mirrors bit_cnt_r on the input side, but
    // tracks sclk_falling edges (the edge on which MISO data actually
    // changes/advances in SPI mode 0). Only after a full 8 edges have
    // elapsed for the CURRENT output byte do we allow the next byte to
    // be loaded or the FSM to advance.
    // -----------------------------------------------------------------
    reg [2:0] out_bit_cnt_r;
    reg       out_byte_done_r; // one-cycle pulse: 8th falling edge of current output byte

    wire entered_status  = (state_r == S_STATUS)  && (state_prev_r != S_STATUS);
    wire entered_r_shift = (state_r == S_R_SHIFT) && (state_prev_r != S_R_SHIFT);

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            out_bit_cnt_r   <= 3'd0;
            out_byte_done_r <= 1'b0;
        end else begin
            out_byte_done_r <= 1'b0;
            if (entered_status || load_hi_pulse || entered_r_shift) begin
                // New output byte just loaded -> restart bit count
                out_bit_cnt_r <= 3'd0;
            end else if (sclk_falling && (state_r == S_STATUS || state_r == S_R_SHIFT)) begin
                if (out_bit_cnt_r == 3'd7) begin
                    out_bit_cnt_r   <= 3'd0;
                    out_byte_done_r <= 1'b1;
                end else begin
                    out_bit_cnt_r <= out_bit_cnt_r + 1'b1;
                end
            end
        end
    end

    // hi_byte_done: fires on the sclk_falling edge that shifts out the
    // HI byte's last (8th) bit -- i.e. exactly when it's safe to load
    // the LO byte in for the next 8 edges.
    wire hi_byte_done = out_byte_done_r && (state_r == S_R_SHIFT);

    // -----------------------------------------------------------------
    // Output shift register (MISO side).
    //   - loaded with the status byte immediately on entering S_STATUS
    //   - loaded with read_hi_r immediately once R_WAIT's data settles
    //   - loaded with read_lo_r only after the HI byte's 8 bits are
    //     fully shifted out (hi_byte_done), not one system clock later
    //   - otherwise just shifts left on every sclk_falling edge
    // -----------------------------------------------------------------
    reg [7:0] shift_out_r;

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            shift_out_r <= 8'd0;
        end else if (entered_status) begin
            shift_out_r <= {5'b0, 1'b0 /*error*/, busy_r, done_i};
        end else if (load_hi_pulse) begin
            shift_out_r <= read_hi_r;
        end else if (hi_byte_done) begin
            shift_out_r <= read_lo_r;
        end else if (sclk_falling) begin
            shift_out_r <= {shift_out_r[6:0], 1'b0};
        end
    end

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            miso <= 1'b0;
        end else if (sclk_falling) begin
            miso <= shift_out_r[7];
        end
    end

    // -----------------------------------------------------------------
    // Main command FSM
    // -----------------------------------------------------------------
    // lo_byte_done: fires on the sclk_falling edge that shifts out the
    // LO byte's last bit while in S_R_SHIFT -- this is what actually
    // ends the READ_COEFF transaction (distinct from hi_byte_done).
    // Since out_bit_cnt_r is reused for both halves of S_R_SHIFT (it
    // gets reset by hi_byte_done via load-detection above... actually
    // hi_byte_done does NOT reset out_bit_cnt_r directly, only
    // entered_status/load_hi_pulse/entered_r_shift do). We add an
    // explicit reset on hi_byte_done below via lo_shift_active.
    // -----------------------------------------------------------------
    reg lo_active_r; // 1 once we've moved on to shifting the LO byte
    always @(posedge clk or posedge rst) begin
        if (rst) begin
            lo_active_r <= 1'b0;
        end else if (entered_r_shift) begin
            lo_active_r <= 1'b0;
        end else if (hi_byte_done) begin
            lo_active_r <= 1'b1;
        end
    end

    wire lo_byte_done = out_byte_done_r && (state_r == S_R_SHIFT) && lo_active_r;

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            state_r     <= S_CMD;
            addr_byte_r <= 8'd0;
            wdata_hi_r  <= 8'd0;
            ext_we      <= 1'b0;
            ext_addr    <= {`ADDR_WIDTH{1'b0}};
            ext_wdata   <= 16'd0;
            start_pulse <= 1'b0;
            busy_r      <= 1'b0;
        end else begin
            ext_we      <= 1'b0;
            start_pulse <= 1'b0;

            if (done_i)
                busy_r <= 1'b0;

            // Ungated auto-advance out of S_R_WAIT the instant data is
            // ready -- no dummy SPI byte required.
            if (load_hi_pulse) begin
                state_r <= S_R_SHIFT;
            end

            // Advance S_R_SHIFT -> S_CMD only once the LO byte has
            // actually finished shifting out over MISO (8 real sclk
            // edges after hi_byte_done), not one system clock later.
            if (lo_byte_done) begin
                state_r <= S_CMD;
            end

            // Likewise for S_STATUS: return to idle only after the
            // status byte's 8 bits have actually shifted out.
            if (out_byte_done_r && state_r == S_STATUS) begin
                state_r <= S_CMD;
            end

            if (cs_n_s) begin
                // CS released: return to idle, ready for next transaction.
                state_r <= S_CMD;
            end else if (byte_done_r) begin
                case (state_r)

                    S_CMD: begin
                        case (shift_in_r)
                            CMD_WRITE_COEFF: state_r <= S_W_ADDR;
                            CMD_READ_COEFF:  state_r <= S_R_ADDR;
                            CMD_START: begin
                                start_pulse <= 1'b1;
                                busy_r      <= 1'b1;
                                state_r     <= S_CMD;
                            end
                            CMD_READ_STATUS: state_r <= S_STATUS;
                            default:          state_r <= S_CMD; // unknown cmd, ignore
                        endcase
                    end

                    S_W_ADDR: begin
                        addr_byte_r <= shift_in_r;
                        state_r     <= S_W_DHI;
                    end

                    S_W_DHI: begin
                        wdata_hi_r <= shift_in_r;
                        state_r    <= S_W_DLO;
                    end

                    S_W_DLO: begin
                        ext_addr  <= addr_byte_r[`ADDR_WIDTH-1:0];
                        ext_wdata <= {wdata_hi_r, shift_in_r};
                        ext_we    <= 1'b1;
                        state_r   <= S_CMD;
                    end

                    S_R_ADDR: begin
                        addr_byte_r <= shift_in_r;
                        ext_addr    <= shift_in_r[`ADDR_WIDTH-1:0];
                        state_r     <= S_R_WAIT;
                    end

                    S_R_WAIT: begin
                        // Left via the ungated load_hi_pulse check above.
                    end

                    S_R_SHIFT: begin
                        // Left via the ungated lo_byte_done check above.
                        // byte_done_r here tracks INPUT (MOSI) bits, which
                        // are irrelevant during this state (master is only
                        // clocking, not driving meaningful MOSI), so no
                        // action needed in this branch.
                    end

                    S_STATUS: begin
                        // Left via the ungated out_byte_done_r check above.
                    end

                    default: state_r <= S_CMD;
                endcase
            end
        end
    end

endmodule