// Byte-stream FIPS 202 sponge with one shared 64-bit permutation datapath.
// Row and column passes use two clocked lane stores. Clear overwrites both stores.
module keccak_sponge (
    input wire clk, rst, start, clear,
    input wire [1:0] mode,
    input wire empty,
    input wire in_valid, in_last,
    input wire [7:0] in_byte,
    output wire in_ready,
    input wire out_ready,
    output wire out_valid,
    output wire [7:0] out_byte
);
    localparam IDLE=0, SCRUB=1, ABSORB_READ=2, ABSORB_BYTE=3,
               PAD_READ=4, PAD_WRITE=5, FINAL_READ=6, FINAL_WRITE=7,
               PARITY_READ=8, PARITY_ACCUM=9,
               RHO_READ=10, RHO_DELTA=11, RHO_ROTATE=12,
               CHI_READ=13, CHI_LATCH=14, CHI_WRITE=15,
               OUT_READ=16, OUT_BYTE=17;
    localparam TO_ABSORB=0, TO_PAD=1, TO_SQUEEZE=2;
    reg [4:0] state, lane, round;
    reg [2:0] column;
    reg [1:0] after_round;
    reg [7:0] rate, suffix, position;
    reg restart, empty_request;
    reg [63:0] lanes [0:24], alternate [0:24];
    reg [63:0] parity [0:4], row_values [0:4];
    reg [63:0] a_data, b_data, theta;
    reg [4:0] a_addr, b_addr;
    reg [63:0] a_write, b_write;
    reg a_we, b_we;
    wire [5:0] shift = {position[2:0], 3'b000};
    wire [4:0] rate_last_lane = rate[7:3] - 1'b1;
    wire [2:0] prev_col = column == 0 ? 3'd4 : column - 1'b1;
    wire [2:0] next_col = column == 4 ? 3'd0 : column + 1'b1;
    wire [2:0] next2_col = column >= 3 ? column - 3'd3 : column + 3'd2;
    wire [63:0] next_parity = parity[next_col];
    wire [5:0] rotate = rotation({27'b0, lane});
    wire [5:0] rotate_right = -rotate;

    assign in_ready = state == ABSORB_BYTE;
    assign out_valid = state == OUT_BYTE;
    assign out_byte = out_valid ? a_data[shift +: 8] : 8'b0;

    function integer rotation(input integer index);
        begin
            case (index)
                0: rotation=0;   1: rotation=1;   2: rotation=62;  3: rotation=28;  4: rotation=27;
                5: rotation=36;  6: rotation=44;  7: rotation=6;   8: rotation=55;  9: rotation=20;
               10: rotation=3;  11: rotation=10; 12: rotation=43; 13: rotation=25; 14: rotation=39;
               15: rotation=41; 16: rotation=45; 17: rotation=15; 18: rotation=21; 19: rotation=8;
               20: rotation=18; 21: rotation=2;  22: rotation=61; 23: rotation=56; 24: rotation=14;
               default: rotation=0;
            endcase
        end
    endfunction

    function [63:0] round_constant(input [4:0] index);
        begin
            case (index)
                 0: round_constant=64'h0000000000000001;  1: round_constant=64'h0000000000008082;
                 2: round_constant=64'h800000000000808a;  3: round_constant=64'h8000000080008000;
                 4: round_constant=64'h000000000000808b;  5: round_constant=64'h0000000080000001;
                 6: round_constant=64'h8000000080008081;  7: round_constant=64'h8000000000008009;
                 8: round_constant=64'h000000000000008a;  9: round_constant=64'h0000000000000088;
                10: round_constant=64'h0000000080008009; 11: round_constant=64'h000000008000000a;
                12: round_constant=64'h000000008000808b; 13: round_constant=64'h800000000000008b;
                14: round_constant=64'h8000000000008089; 15: round_constant=64'h8000000000008003;
                16: round_constant=64'h8000000000008002; 17: round_constant=64'h8000000000000080;
                18: round_constant=64'h000000000000800a; 19: round_constant=64'h800000008000000a;
                20: round_constant=64'h8000000080008081; 21: round_constant=64'h8000000000008080;
                22: round_constant=64'h0000000080000001; 23: round_constant=64'h8000000080008008;
                default: round_constant=0;
            endcase
        end
    endfunction

    function [4:0] pi_index(input [4:0] index);
        begin
            case (index)
                5'd0: pi_index = 5'd0;
                5'd1: pi_index = 5'd10;
                5'd2: pi_index = 5'd20;
                5'd3: pi_index = 5'd5;
                5'd4: pi_index = 5'd15;
                5'd5: pi_index = 5'd16;
                5'd6: pi_index = 5'd1;
                5'd7: pi_index = 5'd11;
                5'd8: pi_index = 5'd21;
                5'd9: pi_index = 5'd6;
                5'd10: pi_index = 5'd7;
                5'd11: pi_index = 5'd17;
                5'd12: pi_index = 5'd2;
                5'd13: pi_index = 5'd12;
                5'd14: pi_index = 5'd22;
                5'd15: pi_index = 5'd23;
                5'd16: pi_index = 5'd8;
                5'd17: pi_index = 5'd18;
                5'd18: pi_index = 5'd3;
                5'd19: pi_index = 5'd13;
                5'd20: pi_index = 5'd14;
                5'd21: pi_index = 5'd24;
                5'd22: pi_index = 5'd9;
                5'd23: pi_index = 5'd19;
                5'd24: pi_index = 5'd4;
                default: pi_index = 0;
            endcase
        end
    endfunction

    always @* begin
        a_addr = lane;
        b_addr = lane;
        a_write = 0;
        b_write = 0;
        a_we = 0;
        b_we = 0;
        case (state)
            SCRUB: begin a_we = 1; b_we = 1; end
            ABSORB_READ, ABSORB_BYTE, OUT_READ, OUT_BYTE: begin
                a_addr = position[7:3];
                a_we = state == ABSORB_BYTE && in_valid;
                a_write = a_data ^ ({56'b0, in_byte} << shift);
            end
            PAD_READ, PAD_WRITE: begin
                a_addr = position[7:3];
                a_we = state == PAD_WRITE;
                a_write = a_data ^ ({56'b0, suffix} << shift);
            end
            FINAL_READ, FINAL_WRITE: begin
                a_addr = rate_last_lane;
                a_we = state == FINAL_WRITE;
                a_write = a_data ^ 64'h8000000000000000;
            end
            RHO_ROTATE: begin
                b_addr = pi_index(lane);
                b_we = 1;
                b_write = (theta << rotate) | (theta >> rotate_right);
            end
            CHI_WRITE: begin
                a_we = 1;
                a_write = row_values[column] ^ ((~row_values[next_col]) & row_values[next2_col]);
                if (lane == 0) a_write = a_write ^ round_constant(round);
            end
            default: ;
        endcase
    end

    // Both arrays use a single synchronous address per cycle. Reads and writes
    // are scheduled on different cycles where the previous value is required.
    always @(posedge clk) begin
        if (rst || clear || start) begin
            a_data <= 0;
            b_data <= 0;
        end else begin
            if (a_we) lanes[a_addr] <= a_write;
            else a_data <= lanes[a_addr];
            if (b_we) alternate[b_addr] <= b_write;
            else b_data <= alternate[b_addr];
        end
    end

    integer i;
    always @(posedge clk) begin
        if (rst || clear || start) begin
            state <= SCRUB;
            lane <= 0; column <= 0; position <= 0; round <= 0; theta <= 0;
            restart <= start && !rst && !clear;
            empty_request <= empty;
            after_round <= TO_ABSORB;
            case (mode)
                0: rate <= 136;
                1: rate <= 72;
                2: rate <= 168;
                3: rate <= 136;
            endcase
            suffix <= mode[1] ? 8'h1f : 8'h06;
            for (i = 0; i < 5; i = i + 1) begin
                parity[i] <= 0;
                row_values[i] <= 0;
            end
        end else begin
            case (state)
                SCRUB: begin
                    if (lane == 24) begin
                        lane <= 0;
                        state <= restart ? (empty_request ? PAD_READ : ABSORB_READ) : IDLE;
                        restart <= 0;
                    end else lane <= lane + 1'b1;
                end
                ABSORB_READ: state <= ABSORB_BYTE;
                ABSORB_BYTE: if (in_valid) begin
                    if (position == rate - 1'b1) begin
                        position <= 0;
                        after_round <= in_last ? TO_PAD : TO_ABSORB;
                        state <= PARITY_READ;
                    end else begin
                        position <= position + 1'b1;
                        state <= in_last ? PAD_READ : ABSORB_READ;
                    end
                end
                PAD_READ: state <= PAD_WRITE;
                PAD_WRITE: state <= FINAL_READ;
                FINAL_READ: state <= FINAL_WRITE;
                FINAL_WRITE: begin
                    position <= 0;
                    after_round <= TO_SQUEEZE;
                    state <= PARITY_READ;
                end
                PARITY_READ: state <= PARITY_ACCUM;
                PARITY_ACCUM: begin
                    parity[column] <= lane < 5 ? a_data : parity[column] ^ a_data;
                    lane <= lane == 24 ? 0 : lane + 1'b1;
                    column <= next_col;
                    state <= lane == 24 ? RHO_READ : PARITY_READ;
                end
                RHO_READ: state <= RHO_DELTA;
                RHO_DELTA: begin
                    theta <= a_data ^ parity[prev_col] ^ {next_parity[62:0], next_parity[63]};
                    state <= RHO_ROTATE;
                end
                RHO_ROTATE: begin
                    lane <= lane == 24 ? 0 : lane + 1'b1;
                    column <= next_col;
                    state <= lane == 24 ? CHI_READ : RHO_READ;
                end
                CHI_READ: state <= CHI_LATCH;
                CHI_LATCH: begin
                    row_values[column] <= b_data;
                    lane <= column == 4 ? lane - 5'd4 : lane + 1'b1;
                    column <= next_col;
                    state <= column == 4 ? CHI_WRITE : CHI_READ;
                end
                CHI_WRITE: begin
                    lane <= lane == 24 ? 0 : lane + 1'b1;
                    column <= next_col;
                    if (lane == 24) begin
                        if (round == 23) begin
                            round <= 0;
                            case (after_round)
                                TO_ABSORB: state <= ABSORB_READ;
                                TO_PAD: state <= PAD_READ;
                                default: state <= OUT_READ;
                            endcase
                        end else begin
                            round <= round + 1'b1;
                            state <= PARITY_READ;
                        end
                    end else if (column == 4) state <= CHI_READ;
                end
                OUT_READ: state <= OUT_BYTE;
                OUT_BYTE: if (out_ready) begin
                    if (position == rate - 1'b1) begin
                        position <= 0;
                        after_round <= TO_SQUEEZE;
                        state <= PARITY_READ;
                    end else begin
                        position <= position + 1'b1;
                        state <= OUT_READ;
                    end
                end
                default: ;
            endcase
        end
    end
endmodule
