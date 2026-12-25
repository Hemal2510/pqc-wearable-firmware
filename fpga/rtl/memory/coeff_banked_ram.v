// A radix-2 butterfly changes exactly one coefficient address bit.
// Parity therefore puts its two operands in different single-port EBRs.
// When both ports address the same bank, port A owns that cycle. The
// controller consumes port B only for opposite-bank pairs or same-address reads.
module coeff_banked_ram #(parameter integer SLOT_BITS = 2, SLOTS = 4) (
    input wire clk,
    input wire [SLOT_BITS+7:0] addr_a, addr_b,
    input wire we_a, we_b,
    input wire [15:0] wdata_a, wdata_b,
    output wire [15:0] rdata_a, rdata_b
);
    wire bank_a = ^addr_a[7:0];
    wire bank_b = ^addr_b[7:0];
    reg read_bank_a, read_bank_b;

    wire [SLOT_BITS+6:0] index_a = {addr_a[SLOT_BITS+7:8], addr_a[6:0]};
    wire [SLOT_BITS+6:0] index_b = {addr_b[SLOT_BITS+7:8], addr_b[6:0]};
    wire [15:0] even_read, odd_read;

    always @(posedge clk) begin
        read_bank_a <= bank_a;
        read_bank_b <= bank_b;
    end

    assign rdata_a = read_bank_a ? odd_read : even_read;
    assign rdata_b = read_bank_b ? odd_read : even_read;

    coeff_ebr_bank #(.SLOT_BITS(SLOT_BITS), .SLOTS(SLOTS)) even_bank (
        .clk(clk), .addr(bank_a ? index_b : index_a),
        .we(bank_a ? (we_b && !bank_b) : we_a),
        .data(bank_a ? wdata_b : wdata_a), .result(even_read)
    );
    coeff_ebr_bank #(.SLOT_BITS(SLOT_BITS), .SLOTS(SLOTS)) odd_bank (
        .clk(clk), .addr(bank_a ? index_a : index_b),
        .we(bank_a ? we_a : (we_b && bank_b)),
        .data(bank_a ? wdata_a : wdata_b), .result(odd_read)
    );
endmodule

module coeff_ebr_bank #(parameter integer SLOT_BITS = 2, SLOTS = 4) (
    input wire clk,
    input wire [SLOT_BITS+6:0] addr,
    input wire we,
    input wire [15:0] data,
    output reg [15:0] result
);
    (* ram_style = "block" *) reg [15:0] words [0:SLOTS*128-1];

    always @(posedge clk) begin
        if (we)
            words[addr] <= data;
        else
            result <= words[addr];
    end
endmodule
