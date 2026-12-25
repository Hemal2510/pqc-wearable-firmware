// Byte-stream FIPS 202 sponge with one round in two fabric cycles.
// mode 0/1/2/3 selects SHA3-256, SHA3-512, SHAKE128, SHAKE256 respectively.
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
    localparam IDLE = 0, ABSORB = 1, PAD = 2, THETA = 3, MIX = 4, SQUEEZE = 5;
    localparam TO_ABSORB = 0, TO_PAD = 1, TO_SQUEEZE = 2;

    reg [2:0] state;
    reg [1:0] after_round;
    reg [7:0] rate, suffix, position;
    reg [4:0] round;
    reg [63:0] lanes [0:24];
    reg [63:0] delta [0:4];
    wire [63:0] parity [0:4], striped [0:24], permuted [0:24], mixed [0:24];
    wire [4:0] lane_index = position[7:3];
    wire [5:0] shift = {position[2:0], 3'b000};
    wire [4:0] final_lane = rate[7:3] - 1'b1;
    wire [63:0] input_mask = {56'b0, in_byte} << shift;
    wire [63:0] suffix_mask = {56'b0, suffix} << shift;
    wire [7:0] lane_byte [0:24];

    assign in_ready = state == ABSORB;
    assign out_valid = state == SQUEEZE;
    assign out_byte = out_valid ? lane_byte[lane_index] : 8'b0;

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

    genvar x, y;
    generate for (x = 0; x < 5; x = x + 1) begin : column
        assign parity[x] = lanes[x] ^ lanes[x+5] ^ lanes[x+10] ^ lanes[x+15] ^ lanes[x+20];
        for (y = 0; y < 5; y = y + 1) begin : row
            localparam INDEX = x + 5*y;
            localparam ROTATE = rotation(INDEX);
            assign lane_byte[INDEX] = lanes[INDEX][shift +: 8];
            assign striped[INDEX] = lanes[INDEX] ^ delta[x];
            assign permuted[y + 5*((2*x + 3*y) % 5)] =
                (striped[INDEX] << ROTATE) | (striped[INDEX] >> (64-ROTATE));
            assign mixed[INDEX] = permuted[INDEX] ^
                ((~permuted[(x+1)%5 + 5*y]) & permuted[(x+2)%5 + 5*y]);
        end
    end endgenerate

    integer i;
    always @(posedge clk) begin
        if (rst || clear || start) begin
            state <= start && !rst && !clear ? (empty ? PAD : ABSORB) : IDLE;
            after_round <= TO_ABSORB;
            position <= 0;
            round <= 0;
            case (mode)
                0: rate <= 136;
                1: rate <= 72;
                2: rate <= 168;
                3: rate <= 136;
            endcase
            suffix <= mode[1] ? 8'h1f : 8'h06;
            for (i = 0; i < 25; i = i + 1)
                lanes[i] <= 0;
            for (i = 0; i < 5; i = i + 1)
                delta[i] <= 0;
        end else begin
            case (state)
                ABSORB: if (in_valid) begin
                    for (i = 0; i < 25; i = i + 1)
                        if (lane_index == i)
                            lanes[i] <= lanes[i] ^ input_mask;
                    if (position == rate - 1'b1) begin
                        position <= 0;
                        after_round <= in_last ? TO_PAD : TO_ABSORB;
                        state <= THETA;
                    end else begin
                        position <= position + 1'b1;
                        if (in_last) state <= PAD;
                    end
                end
                PAD: begin
                    for (i = 0; i < 25; i = i + 1)
                        if (lane_index == i || final_lane == i)
                            lanes[i] <= lanes[i] ^ (lane_index == i ? suffix_mask : 64'b0) ^
                                        (final_lane == i ? 64'h8000000000000000 : 64'b0);
                    position <= 0;
                    after_round <= TO_SQUEEZE;
                    state <= THETA;
                end
                THETA: begin
                    for (i = 0; i < 5; i = i + 1)
                        delta[i] <= parity[(i+4)%5] ^ {parity[(i+1)%5][62:0], parity[(i+1)%5][63]};
                    state <= MIX;
                end
                MIX: begin
                    lanes[0] <= mixed[0] ^ round_constant(round);
                    for (i = 1; i < 25; i = i + 1)
                        lanes[i] <= mixed[i];
                    if (round == 23) begin
                        round <= 0;
                        case (after_round)
                            TO_ABSORB: state <= ABSORB;
                            TO_PAD: state <= PAD;
                            default: state <= SQUEEZE;
                        endcase
                    end else begin
                        round <= round + 1'b1;
                        state <= THETA;
                    end
                end
                SQUEEZE: if (out_ready) begin
                    if (position == rate - 1'b1) begin
                        position <= 0;
                        after_round <= TO_SQUEEZE;
                        state <= THETA;
                    end else begin
                        position <= position + 1'b1;
                    end
                end
                default: ;
            endcase
        end
    end
endmodule
