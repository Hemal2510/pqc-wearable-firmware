`include "params.vh"

// Versioned mode-0 SPI transport. Each mutating request commits on CS rising.
// Invalid or incomplete uploads leave their destination invalid.
module spi_poly #(
    parameter integer SLOTS = 1,
    parameter integer FAST_CLOCK = 0,
    parameter integer MATRIX = 0,
    parameter integer FULL = 0,
    parameter integer SLOT_BITS = 2
) (
    input wire clk, rst, sclk, cs_n, mosi,
    output wire miso,
    output reg ext_we,
    output reg [SLOT_BITS+7:0] ext_addr,
    output reg [15:0] ext_wdata,
    input wire [15:0] ext_rdata,
    output reg start_pulse, start_inv_pulse, start_poly_pulse, start_matrix_pulse, reset_pulse,
    output reg [7:0] operation,
    output reg [SLOT_BITS-1:0] dst, lhs, rhs,
    input wire busy_i, done_i,
    input wire kem_busy, kem_done,
    output reg kem_start,
    output reg [255:0] kem_message, public_hash,
    output reg [10:0] response_addr,
    input wire [7:0] response_data,
    output wire done_irq
);
    localparam INFO = 8'h10, LOAD = 8'h11, RUN = 8'h12,
               STATUS = 8'h13, READ = 8'h14, RESET = 8'h15, CLEAN = 8'h16,
               LOAD_PACKED = 8'h17, READ_PACKED = 8'h18,
               LOAD_HASH = 8'h19, ENCAP = 8'h1a, READ_ENCAP = 8'h1b;
    localparam ERR_FRAME = 8'd1, ERR_BUSY = 8'd2,
               ERR_DATA = 8'd3, ERR_STATE = 8'd4;
    localparam [7:0] SLOT_COUNT = SLOTS;

    (* async_reg = "true" *) reg [1:0] clk_sync, cs_sync, data_sync;
    reg clk_prev, cs_prev;
    wire selected = !cs_sync[1];
    wire bit_edge = selected && clk_sync[1] && !clk_prev;
    reg [2:0] bits;
    reg [6:0] rx_shift;
    wire [7:0] rx = {rx_shift, data_sync[1]};
    reg [7:0] tx;
    assign miso = selected ? tx[7] : 1'b0;

    reg [10:0] count;
    reg [7:0] cmd, request, slot, op, src_a, src_b, len_hi, len_lo, data_hi;
    reg [7:0] status_request, active_request, error_code;
    reg [15:0] crc_rx, crc_seen, crc_tx;
    reg [7:0] read_low;
    reg read_allowed, bad_data, blocked, load_domain;
    reg [SLOTS-1:0] valid;
    // 0 = normal coefficients, 1 = FIPS 203 NTT representation
    reg [SLOTS-1:0] domain;
    reg scrubbing, running, saw_busy, completed, result_domain;
    reg [SLOT_BITS+7:0] scrub_addr, scrub_last;
    reg matrix_running;
    reg kem_running, have_hash, have_response, job_dirty;
    wire clean_cmd = MATRIX && cmd == CLEAN;
    wire load_cmd = cmd == LOAD || (MATRIX && cmd == LOAD_PACKED);
    wire kem_cmd = FULL && (cmd == LOAD_HASH || cmd == ENCAP);
    wire [4:0] kem_byte_index = count[4:0] - 5'd2;
    wire job_busy = kem_running ? kem_busy : busy_i;
    wire job_done = kem_running ? kem_done : done_i;
    wire [9:0] payload_end = cmd == LOAD_PACKED ? 10'd389 : 10'd517;
    reg [1:0] pack_phase;
    reg [11:0] pack_first, pending_value;
    reg [7:0] pack_index;
    reg pending_write;
    wire matrix_allowed;
    wire public_operands_ready;
    generate if (MATRIX) begin : matrix_slots
        assign public_operands_ready = (&valid[18:7]) && (&domain[18:7]);
        assign matrix_allowed = public_operands_ready && (&valid[2:0]) && !(|domain[2:0]);
    end else begin : no_matrix_slots
        assign matrix_allowed = 1'b0;
        assign public_operands_ready = 1'b0;
    end endgenerate
    wire unavailable = scrubbing || running;
    wire [9:0] load_index = (count - 10'd6) >> 1;
    wire load_slot_ok = slot < SLOT_COUNT;
    wire run_slots_ok = slot < (MATRIX ? 7 : SLOT_COUNT) && src_a < SLOT_COUNT && src_b < SLOT_COUNT;
    wire a_domain = domain[src_a[SLOT_BITS-1:0]];
    wire b_domain = domain[src_b[SLOT_BITS-1:0]];
    wire transform_ok = slot == src_a && src_b == 0 &&
                        ((op == 1 && !a_domain) || (op == 2 && a_domain));
    wire polynomial_ok = valid[src_b[SLOT_BITS-1:0]] &&
        ((op == 3 && a_domain && b_domain) || (op == 4 && a_domain == b_domain) ||
         (op == 5 && a_domain && b_domain && valid[slot[SLOT_BITS-1:0]] && domain[slot[SLOT_BITS-1:0]]));
    wire run_allowed = run_slots_ok && valid[src_a[SLOT_BITS-1:0]] &&
                       (transform_ok || polynomial_ok);
    assign done_irq = completed;

    function [15:0] crc_byte;
        input [15:0] initial_crc;
        input [7:0] data;
        integer i;
        reg [15:0] c;
        begin
            c = initial_crc ^ {data, 8'h00};
            for (i = 0; i < 8; i = i + 1)
                c = {c[14:0], 1'b0} ^ (16'h1021 & {16{c[15]}});
            crc_byte = c;
        end
    endfunction

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            clk_sync <= 0; cs_sync <= 2'b11; data_sync <= 0;
            clk_prev <= 0; cs_prev <= 1;
        end else begin
            clk_sync <= {clk_sync[0], sclk};
            cs_sync <= {cs_sync[0], cs_n};
            data_sync <= {data_sync[0], mosi};
            clk_prev <= clk_sync[1];
            cs_prev <= cs_sync[1];
        end
    end

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            bits <= 0; rx_shift <= 0; tx <= 0; count <= 0;
            cmd <= 0; request <= 0; slot <= 0; op <= 0; src_a <= 0; src_b <= 0;
            len_hi <= 0; len_lo <= 0; data_hi <= 0;
            status_request <= 0; active_request <= 0; error_code <= 0;
            crc_rx <= 16'hffff; crc_seen <= 0; crc_tx <= 16'hffff;
            read_low <= 0; read_allowed <= 0; bad_data <= 0; blocked <= 0; load_domain <= 0;
            valid <= 0; domain <= 0;
            scrubbing <= 1; scrub_addr <= 0; scrub_last <= SLOTS * 256 - 1; running <= 0; saw_busy <= 0;
            completed <= 0; result_domain <= 0; matrix_running <= 0;
            kem_running <= 0; kem_start <= 0; have_hash <= 0; have_response <= 0;
            job_dirty <= 0;
            kem_message <= 0; public_hash <= 0; response_addr <= 0;
            pack_phase <= 0; pack_first <= 0; pack_index <= 0;
            pending_write <= 0; pending_value <= 0;
            ext_we <= 0; ext_addr <= 0; ext_wdata <= 0;
            start_pulse <= 0; start_inv_pulse <= 0; start_poly_pulse <= 0;
            start_matrix_pulse <= 0; reset_pulse <= 0;
            operation <= 0; dst <= 0; lhs <= 0; rhs <= 0;
        end else begin
            ext_we <= 0; start_pulse <= 0; start_inv_pulse <= 0; start_poly_pulse <= 0;
            start_matrix_pulse <= 0; reset_pulse <= 0;
            kem_start <= 0;
            if (kem_start)
                kem_message <= 0;
            if (pending_write) begin
                ext_addr <= ext_addr + 1'b1;
                ext_wdata <= {4'b0, pending_value};
                ext_we <= 1;
                pending_write <= 0;
                pending_value <= 0;
            end
            if (scrubbing) begin
                ext_addr <= scrub_addr;
                ext_wdata <= 0;
                ext_we <= 1;
                if (scrub_addr == scrub_last)
                    scrubbing <= 0;
                else
                    scrub_addr <= scrub_addr + 1'b1;
            end
            if (running && job_busy)
                saw_busy <= 1;
            if (running && saw_busy && job_done) begin
                running <= 0;
                completed <= 1;
                status_request <= active_request;
                error_code <= 0;
                if (FULL && kem_running) begin
                    have_response <= 1;
                    kem_running <= 0;
                end else if (MATRIX && matrix_running) begin
                    valid <= valid | 19'h00078;
                    domain <= domain & ~19'h00078;
                end else begin
                    valid[dst] <= 1;
                    domain[dst] <= result_domain;
                end
            end

            if (!selected) begin
                if (!cs_prev && (load_cmd || cmd == RUN || cmd == RESET || clean_cmd || kem_cmd)) begin
                    status_request <= request;
                    completed <= 0;
                    if (bits != 0 || crc_rx != crc_seen ||
                        (load_cmd && count != payload_end + 2) ||
                        (kem_cmd && count != 36) ||
                        (cmd == RUN && count != 8) ||
                        ((cmd == RESET || clean_cmd) && count != 4)) begin
                        error_code <= ERR_FRAME;
                        kem_message <= 0;
                    end else if (cmd == RESET || (clean_cmd && !blocked && !unavailable)) begin
                        error_code <= 0;
                        valid <= clean_cmd ? (valid & ~19'h0007f) : 0;
                        domain <= clean_cmd ? (domain & ~19'h0007f) : 0;
                        matrix_running <= 0;
                        kem_running <= 0;
                        kem_message <= 0;
                        have_response <= 0;
                        job_dirty <= 0;
                        if (!clean_cmd) begin
                            have_hash <= 0;
                            public_hash <= 0;
                        end
                        ext_wdata <= 0;
                        running <= 0; saw_busy <= 0;
                        reset_pulse <= 1;
                        scrubbing <= 1; scrub_addr <= 0;
                        scrub_last <= clean_cmd ? 7 * 256 - 1 : SLOTS * 256 - 1;
                    end else if (blocked || unavailable) begin
                        error_code <= ERR_BUSY;
                        kem_message <= 0;
                    end else if (kem_cmd) begin
                        have_response <= 0;
                        if (!public_operands_ready || job_dirty || (cmd == ENCAP && !have_hash)) begin
                            error_code <= ERR_STATE;
                            kem_message <= 0;
                        end else if (cmd == LOAD_HASH) begin
                            error_code <= 0;
                            have_hash <= 1;
                        end else begin
                            error_code <= 0;
                            active_request <= request;
                            running <= 1; saw_busy <= 0;
                            kem_running <= 1; kem_start <= 1;
                            job_dirty <= 1;
                        end
                    end else if (load_cmd) begin
                        if (!load_slot_ok || bad_data || {len_hi, len_lo} != 16'd256 ||
                            (FULL && slot < 7) ||
                            (MATRIX && slot >= 7 && !load_domain))
                            error_code <= ERR_DATA;
                        else begin
                            error_code <= 0;
                            valid[slot[SLOT_BITS-1:0]] <= 1;
                            domain[slot[SLOT_BITS-1:0]] <= load_domain;
                        end
                    end else if (MATRIX && !FULL && cmd == RUN && op == 6) begin
                        if (!matrix_allowed || slot != 0 || src_a != 0 || src_b != 0) begin
                            error_code <= ERR_STATE;
                        end else begin
                            error_code <= 0;
                            valid <= valid & ~19'h0007f;
                            active_request <= request;
                            matrix_running <= 1;
                            running <= 1; saw_busy <= 0;
                            start_matrix_pulse <= 1;
                        end
                    end else if (!run_allowed || cmd != RUN || FULL) begin
                        error_code <= ERR_STATE;
                    end else begin
                        error_code <= 0;
                        valid[slot[SLOT_BITS-1:0]] <= 0;
                        active_request <= request;
                        matrix_running <= 0;
                        operation <= op; dst <= slot[SLOT_BITS-1:0]; lhs <= src_a[SLOT_BITS-1:0]; rhs <= src_b[SLOT_BITS-1:0];
                        running <= 1; saw_busy <= 0;
                        start_pulse <= op == 1;
                        start_inv_pulse <= op == 2;
                        start_poly_pulse <= op >= 3;
                        result_domain <= op == 1 || (op >= 3 && a_domain);
                    end
                end
                count <= 0; bits <= 0; cmd <= 0; request <= 0; tx <= 0;
                rx_shift <= 0; data_hi <= 0; read_low <= 0;
                crc_rx <= 16'hffff; crc_seen <= 0; crc_tx <= 16'hffff;
                read_allowed <= 0; bad_data <= 0; blocked <= 0;
                pack_phase <= 0; pack_first <= 0; pack_index <= 0;
            end else if (bit_edge) begin
                rx_shift <= rx[6:0];
                bits <= bits + 1'b1;
                tx <= {tx[6:0], 1'b0};
                if (bits == 7) begin
                    tx <= 0;
                    if (count != 2047) count <= count + 1'b1;
                    if (count == 0) begin
                        cmd <= rx;
                        blocked <= unavailable;
                        crc_rx <= crc_byte(16'hffff, rx);
                        if (FULL && !unavailable &&
                            (rx == LOAD_HASH || rx == ENCAP || rx == LOAD || rx == LOAD_PACKED))
                            have_response <= 0;
                        if (FULL && !unavailable && (rx == LOAD_HASH || rx == LOAD || rx == LOAD_PACKED))
                            have_hash <= 0;
                    end else begin
                        case (cmd)
                            INFO: case (count)
                                1: tx <= 8'ha5;
                                2: tx <= 8'h5a;
                                3: tx <= FULL ? 8'h03 : (MATRIX ? 8'h02 : 8'h01);
                                4: tx <= SLOTS;
                                5: tx <= {4'b0, FULL != 0, MATRIX != 0, FAST_CLOCK != 0, 1'b1};
                                default: ;
                            endcase
                            STATUS: case (count)
                                1: tx <= 8'ha5;
                                2: tx <= status_request;
                                3: tx <= {4'b0, scrubbing, |valid, running, completed};
                                4: tx <= error_code;
                                default: ;
                            endcase
                            LOAD, LOAD_PACKED: if (load_cmd) begin
                                if (count < payload_end) crc_rx <= crc_byte(crc_rx, rx);
                                if (count == 1) request <= rx;
                                if (count == 2) begin
                                    slot <= {1'b0, rx[6:0]};
                                    load_domain <= rx[7];
                                    if (!blocked && !unavailable && rx[6:0] < SLOT_COUNT)
                                        valid[rx[SLOT_BITS-1:0]] <= 0;
                                end
                                if (count == 3) len_hi <= rx;
                                if (count == 4) len_lo <= rx;
                                if (cmd == LOAD && count >= 5 && count < payload_end) begin
                                    if (count[0]) data_hi <= rx;
                                    else if ({data_hi, rx} >= 16'd3329) bad_data <= 1;
                                    else if (!blocked && !unavailable && load_slot_ok && (!FULL || slot >= 7)) begin
                                        ext_addr <= {slot[SLOT_BITS-1:0], load_index[7:0]};
                                        ext_wdata <= {data_hi, rx};
                                        ext_we <= 1;
                                    end
                                end
                                if (MATRIX && cmd == LOAD_PACKED && count >= 5 && count < payload_end) begin
                                    case (pack_phase)
                                        0: begin pack_first[7:0] <= rx; pack_phase <= 1; end
                                        1: begin
                                            pack_first[11:8] <= rx[3:0];
                                            data_hi[3:0] <= rx[7:4];
                                            pack_phase <= 2;
                                        end
                                        2: begin
                                            if (pack_first >= 12'd3329 || {rx, data_hi[3:0]} >= 12'd3329)
                                                bad_data <= 1;
                                            else if (!blocked && !unavailable && load_slot_ok && (!FULL || slot >= 7)) begin
                                                ext_addr <= {slot[SLOT_BITS-1:0], pack_index};
                                                ext_wdata <= {4'b0, pack_first};
                                                ext_we <= 1;
                                                pending_write <= 1;
                                                pending_value <= {rx, data_hi[3:0]};
                                            end
                                            pack_index <= pack_index + 2'd2;
                                            pack_phase <= 0;
                                        end
                                        default: ;
                                    endcase
                                end
                                if (count == payload_end) crc_seen[15:8] <= rx;
                                if (count == payload_end + 1) crc_seen[7:0] <= rx;
                            end
                            LOAD_HASH, ENCAP: if (kem_cmd) begin
                                if (count == 1) request <= rx;
                                if (count < 34) crc_rx <= crc_byte(crc_rx, rx);
                                if (count >= 2 && count < 34 && !blocked && !unavailable) begin
                                    if (cmd == LOAD_HASH)
                                        public_hash[{kem_byte_index,3'b0} +: 8] <= rx;
                                    else
                                        kem_message[{kem_byte_index,3'b0} +: 8] <= rx;
                                end
                                if (count == 34) crc_seen[15:8] <= rx;
                                if (count == 35) crc_seen[7:0] <= rx;
                            end
                            RUN, RESET, CLEAN: if (cmd != CLEAN || MATRIX) begin
                                if (count == 1) request <= rx;
                                if (count < (cmd == RUN ? 6 : 2)) crc_rx <= crc_byte(crc_rx, rx);
                                if (cmd == RUN) begin
                                    case (count)
                                        2: op <= rx;
                                        3: slot <= rx;
                                        4: src_a <= rx;
                                        5: src_b <= rx;
                                        6: crc_seen[15:8] <= rx;
                                        7: crc_seen[7:0] <= rx;
                                        default: ;
                                    endcase
                                end else begin
                                    if (count == 2) crc_seen[15:8] <= rx;
                                    if (count == 3) crc_seen[7:0] <= rx;
                                end
                            end
                            READ_ENCAP: if (FULL) begin
                                if (count == 1) request <= rx;
                                if (count == 2 && rx == 0 && have_response && !blocked &&
                                    !unavailable && request == status_request) begin
                                    read_allowed <= 1;
                                    response_addr <= 0;
                                    tx <= 8'ha5;
                                end
                                if (read_allowed && count >= 3 && count < 1123) begin
                                    tx <= response_data;
                                    crc_tx <= crc_byte(crc_tx, response_data);
                                    if (response_addr != 1119)
                                        response_addr <= response_addr + 1'b1;
                                end
                                if (read_allowed && count == 1123) tx <= crc_tx[15:8];
                                if (read_allowed && count == 1124) tx <= crc_tx[7:0];
                            end
                            READ, READ_PACKED: if (!FULL && (cmd == READ || MATRIX)) begin
                                if (count == 1) request <= rx;
                                if (count == 2 && rx < SLOT_COUNT && !blocked &&
                                    !unavailable && valid[rx[SLOT_BITS-1:0]] && request == status_request) begin
                                    read_allowed <= 1;
                                    ext_addr <= {rx[SLOT_BITS-1:0], 8'h00};
                                    tx <= 8'ha5;
                                end
                                if (cmd == READ && read_allowed && count >= 3 && count < 515) begin
                                    if (count[0]) begin
                                        tx <= ext_rdata[15:8];
                                        read_low <= ext_rdata[7:0];
                                        crc_tx <= crc_byte(crc_tx, ext_rdata[15:8]);
                                        if (ext_addr[7:0] != 8'hff)
                                            ext_addr <= ext_addr + 1'b1;
                                    end else begin
                                        tx <= read_low;
                                        crc_tx <= crc_byte(crc_tx, read_low);
                                    end
                                end
                                if (cmd == READ && read_allowed && count == 515) tx <= crc_tx[15:8];
                                if (cmd == READ && read_allowed && count == 516) tx <= crc_tx[7:0];
                                if (MATRIX && cmd == READ_PACKED && read_allowed) begin
                                    if (count >= 3 && count < 387) begin
                                        case (pack_phase)
                                            0: begin
                                                tx <= ext_rdata[7:0];
                                                crc_tx <= crc_byte(crc_tx, ext_rdata[7:0]);
                                                read_low[3:0] <= ext_rdata[11:8];
                                                ext_addr <= ext_addr + 1'b1;
                                                pack_phase <= 1;
                                            end
                                            1: begin
                                                tx <= {ext_rdata[3:0], read_low[3:0]};
                                                crc_tx <= crc_byte(crc_tx, {ext_rdata[3:0], read_low[3:0]});
                                                read_low <= ext_rdata[11:4];
                                                if (ext_addr[7:0] != 8'hff)
                                                    ext_addr <= ext_addr + 1'b1;
                                                pack_phase <= 2;
                                            end
                                            2: begin
                                                tx <= read_low;
                                                crc_tx <= crc_byte(crc_tx, read_low);
                                                pack_phase <= 0;
                                            end
                                            default: ;
                                        endcase
                                    end
                                    if (count == 387) tx <= crc_tx[15:8];
                                    if (count == 388) tx <= crc_tx[7:0];
                                end
                            end
                            default: ;
                        endcase
                    end
                end
            end
        end
    end
endmodule
