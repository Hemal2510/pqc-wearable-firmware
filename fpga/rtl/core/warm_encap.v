// Complete ML-KEM-768 encapsulation after public operands and H(ek) are loaded.
// Result address 0..1087 is c and 1088..1119 is K.
module warm_encap (
    input wire clk, rst, start,
    input wire [255:0] message, public_hash,
    input wire matrix_done,
    output wire start_matrix,
    output wire busy, done,
    output wire poly_use, poly_we,
    output wire [12:0] poly_addr,
    output wire [15:0] poly_data,
    input wire [15:0] poly_read,
    input wire [10:0] response_addr,
    output reg [7:0] response_data
);
    localparam SCRUB=0, IDLE=1, G_START=2, G_ABSORB=3, G_SQUEEZE=4,
               NOISE_START=5, NOISE_ABSORB=6, NOISE_LOW=7, NOISE_HIGH=8,
               MATRIX_START=9, MATRIX_WAIT=10, RESULT_READ=11, DIV_INIT=12,
               DIV_STEP=13, PACK=14, EMIT=15, DONE=16;
    reg [4:0] state;
    reg [255:0] m, seed;
    reg [7:0] index, coefficient;
    reg [2:0] nonce, row;
    reg [3:0] high_noise;
    reg [10:0] clear_index, out_index;
    reg signed [2:0] errors [0:1023], err;
    reg [7:0] response [0:1119];
    reg [21:0] numerator, divisor;
    reg [10:0] quotient;
    reg [3:0] iterations;
    reg [16:0] pack_bytes;
    reg [4:0] pack_bits;
    wire noise_write = (state == NOISE_LOW && out_valid) || state == NOISE_HIGH;
    wire [9:0] error_addr = state == SCRUB ? clear_index[9:0] :
                            noise_write ? {nonce[1:0] - 2'd3, coefficient} :
                            {row[1:0], coefficient};
    wire [3:0] sample_bits = state == NOISE_HIGH ? high_noise : sponge_byte[3:0];
    wire signed [2:0] sample = {2'b0, sample_bits[0]} + {2'b0, sample_bits[1]} -
                               {2'b0, sample_bits[2]} - {2'b0, sample_bits[3]};
    wire [11:0] sample_q = sample[2] ? 12'd3329 + {{9{sample[2]}}, sample} : {9'b0, sample};
    wire [7:0] message_octet = m[{coefficient[7:3],3'b0} +: 8];
    wire [13:0] displaced = {2'b0, poly_read[11:0]} + (row == 3 && message_octet[coefficient[2:0]] ?
                               14'd1665 : 14'd0) + 14'd3329;
    // Input bound: 0 <= poly <= 3328, -2 <= error <= 2.
    wire [13:0] adjusted = displaced + {{11{err[2]}}, err};
    wire [12:0] first_reduction = adjusted >= 14'd6658 ? adjusted - 14'd6658 : adjusted;
    wire [11:0] residue = first_reduction >= 13'd3329 ? first_reduction - 13'd3329 :
                                                                           first_reduction[11:0];
    wire [3:0] precision = row == 3 ? 4'd4 : 4'd10;
    wire [10:0] quotient_mask = row == 3 ? 11'h00f : 11'h3ff;

    wire in_ready, out_valid;
    wire [7:0] sponge_byte;
    wire g_input = state == G_ABSORB;
    wire [4:0] input_index = index[4:0];
    wire [7:0] input_byte = g_input ?
        (index[5] ? public_hash[{input_index,3'b0} +: 8] : m[{input_index,3'b0} +: 8]) :
        (index == 32 ? {5'b0, nonce} : seed[{input_index,3'b0} +: 8]);
    keccak_sponge sponge (
        .clk(clk), .rst(rst), .start(state == G_START || state == NOISE_START),
        .clear(state == MATRIX_START || state == DONE),
        .mode(state == G_START ? 2'd1 : 2'd3), .empty(1'b0),
        .in_valid(g_input || state == NOISE_ABSORB), .in_last(g_input ? index == 63 : index == 32),
        .in_byte(input_byte), .in_ready(in_ready),
        .out_ready(state == G_SQUEEZE || state == NOISE_LOW),
        .out_valid(out_valid), .out_byte(sponge_byte)
    );

    assign busy = state != IDLE && state != DONE;
    assign done = state == DONE;
    assign start_matrix = state == MATRIX_START;
    assign poly_we = noise_write && nonce < 3;
    assign poly_use = poly_we || state == RESULT_READ || state == DIV_INIT;
    assign poly_addr = {poly_we ? {2'b0, nonce} : 5'd3 + {2'b0, row}, coefficient};
    assign poly_data = {4'b0, sample_q};

    // The response is read externally only after completion. Separate read and
    // write ports allow EBR inference without a reset on the memory array.
    always @(posedge clk) begin
        response_data <= response[response_addr];
        err <= errors[error_addr];
        if (!rst) begin
            if (state == SCRUB) begin
                response[clear_index] <= 0;
                if (clear_index < 1024)
                    errors[error_addr] <= 0;
            end
            if (noise_write && nonce >= 3)
                errors[error_addr] <= sample;
            if (state == G_SQUEEZE && out_valid && index < 32)
                response[11'd1088 + index] <= sponge_byte;
            if (state == EMIT && pack_bits >= 8)
                response[out_index] <= pack_bytes[7:0];
        end
    end

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            state <= SCRUB;
            clear_index <= 0;
            m <= 0; seed <= 0; index <= 0; coefficient <= 0;
            nonce <= 0; row <= 0; high_noise <= 0;
            out_index <= 0; numerator <= 0; divisor <= 0;
            quotient <= 0; iterations <= 0; pack_bytes <= 0; pack_bits <= 0;
        end else begin
            case (state)
                SCRUB: begin
                    if (clear_index == 1119) state <= IDLE;
                    else clear_index <= clear_index + 1'b1;
                end
                IDLE: if (start) begin
                    m <= message;
                    state <= G_START;
                end
                G_START, NOISE_START: begin
                    index <= 0;
                    state <= state == G_START ? G_ABSORB : NOISE_ABSORB;
                end
                G_ABSORB, NOISE_ABSORB: if (in_ready) begin
                    if ((state == G_ABSORB && index == 63) ||
                        (state == NOISE_ABSORB && index == 32)) begin
                        index <= 0;
                        coefficient <= 0;
                        state <= state == G_ABSORB ? G_SQUEEZE : NOISE_LOW;
                    end else index <= index + 1'b1;
                end
                G_SQUEEZE: if (out_valid) begin
                    if (index >= 32)
                        seed[{index[4:0],3'b0} +: 8] <= sponge_byte;
                    if (index == 63) begin
                        nonce <= 0;
                        state <= NOISE_START;
                    end else index <= index + 1'b1;
                end
                NOISE_LOW: if (out_valid) begin
                    high_noise <= sponge_byte[7:4];
                    coefficient <= coefficient + 1'b1;
                    state <= NOISE_HIGH;
                end
                NOISE_HIGH: begin
                    high_noise <= 0;
                    coefficient <= coefficient + 1'b1;
                    if (coefficient == 255) begin
                        if (nonce == 6) begin
                            seed <= 0;
                            state <= MATRIX_START;
                        end else begin
                            nonce <= nonce + 1'b1;
                            state <= NOISE_START;
                        end
                    end else state <= NOISE_LOW;
                end
                MATRIX_START: state <= MATRIX_WAIT;
                MATRIX_WAIT: if (matrix_done) begin
                    row <= 0;
                    coefficient <= 0;
                    out_index <= 0;
                    state <= RESULT_READ;
                end
                RESULT_READ: state <= DIV_INIT;
                DIV_INIT: begin
                    numerator <= ({10'b0, residue} << precision) + 22'd1664;
                    divisor <= 22'd3329 << precision;
                    quotient <= 0;
                    iterations <= precision;
                    state <= DIV_STEP;
                end
                DIV_STEP: begin
                    quotient <= {quotient[9:0], numerator >= divisor};
                    if (numerator >= divisor)
                        numerator <= numerator - divisor;
                    divisor <= divisor >> 1;
                    iterations <= iterations - 1'b1;
                    if (iterations == 0) state <= PACK;
                end
                PACK: begin
                    pack_bytes <= pack_bytes | ({6'b0, quotient & quotient_mask} << pack_bits);
                    pack_bits <= pack_bits + precision;
                    state <= EMIT;
                end
                EMIT: begin
                    if (pack_bits >= 8) begin
                        out_index <= out_index + 1'b1;
                        pack_bytes <= pack_bytes >> 8;
                        pack_bits <= pack_bits - 8;
                    end else if (coefficient == 255 && row == 3) begin
                        m <= 0;
                        state <= DONE;
                    end else begin
                        coefficient <= coefficient + 1'b1;
                        if (coefficient == 255) row <= row + 1'b1;
                        state <= RESULT_READ;
                    end
                end
                DONE: state <= IDLE;
                default: state <= SCRUB;
            endcase
        end
    end
endmodule
