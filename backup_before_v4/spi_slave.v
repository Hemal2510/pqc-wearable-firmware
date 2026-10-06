`include "params.vh"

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
    output reg  start_inv_pulse,   // v4: command 0x05 = inverse NTT
    input  wire busy_i,            // v4: busy comes from the controller
    input  wire done_i
);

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

    reg [7:0] shift_in_r;
    reg [2:0] bit_cnt_r;
    reg       byte_done_r;

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            shift_in_r  <= 8'd0;
            bit_cnt_r   <= 3'd0;
            byte_done_r <= 1'b0;
        end else begin
            byte_done_r <= 1'b0;
            if (cs_n_s) begin
                bit_cnt_r <= 3'd0;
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

    localparam CMD_WRITE_COEFF  = 8'h01;
    localparam CMD_READ_COEFF   = 8'h02;
    localparam CMD_START        = 8'h03;
    localparam CMD_READ_STATUS  = 8'h04;
    localparam CMD_START_INV    = 8'h05;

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

    reg [2:0] state_prev_r;
    always @(posedge clk or posedge rst) begin
        if (rst) state_prev_r <= S_CMD;
        else     state_prev_r <= state_r;
    end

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

    reg [2:0] out_bit_cnt_r;
    reg       out_byte_done_r;

    wire entered_status  = (state_r == S_STATUS)  && (state_prev_r != S_STATUS);
    wire entered_r_shift = (state_r == S_R_SHIFT) && (state_prev_r != S_R_SHIFT);

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            out_bit_cnt_r   <= 3'd0;
            out_byte_done_r <= 1'b0;
        end else begin
            out_byte_done_r <= 1'b0;
            if (entered_status || load_hi_pulse || entered_r_shift) begin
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

    wire hi_byte_done = out_byte_done_r && (state_r == S_R_SHIFT);

    reg [7:0] shift_out_r;

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            shift_out_r <= 8'd0;
        end else if (entered_status) begin
            shift_out_r <= {5'b0, 1'b0 /*error*/, busy_i, done_i};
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

    reg lo_active_r;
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
            start_inv_pulse <= 1'b0;
        end else begin
            ext_we      <= 1'b0;
            start_pulse <= 1'b0;
            start_inv_pulse <= 1'b0;

            if (load_hi_pulse) begin
                state_r <= S_R_SHIFT;
            end

            if (lo_byte_done) begin
                state_r <= S_CMD;
            end

            if (out_byte_done_r && state_r == S_STATUS) begin
                state_r <= S_CMD;
            end

            if (cs_n_s) begin
                state_r <= S_CMD;
            end else if (byte_done_r) begin
                case (state_r)

                    S_CMD: begin
                        case (shift_in_r)
                            CMD_WRITE_COEFF: state_r <= S_W_ADDR;
                            CMD_READ_COEFF:  state_r <= S_R_ADDR;
                            CMD_START: begin
                                start_pulse <= 1'b1;
                                state_r     <= S_CMD;
                            end
                            CMD_START_INV: begin
                                start_inv_pulse <= 1'b1;
                                state_r         <= S_CMD;
                            end
                            CMD_READ_STATUS: state_r <= S_STATUS;
                            default:          state_r <= S_CMD;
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
                    end

                    S_R_SHIFT: begin
                    end

                    S_STATUS: begin
                    end

                    default: state_r <= S_CMD;
                endcase
            end
        end
    end

endmodule
