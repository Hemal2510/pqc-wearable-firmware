`include "params.vh"

module coeff_ram (
    input  wire                    clk,
    input  wire [`ADDR_WIDTH-1:0]  addr_a,
    input  wire                    we_a,
    input  wire [15:0]             wdata_a,
    output reg  [15:0]             rdata_a,
    input  wire [`ADDR_WIDTH-1:0]  addr_b,
    input  wire                    we_b,
    input  wire [15:0]             wdata_b,
    output reg  [15:0]             rdata_b
);

    localparam DEPTH = 256;

    reg [15:0] mem [0:DEPTH-1];

    integer init_i;
    initial begin
        for (init_i = 0; init_i < DEPTH; init_i = init_i + 1)
            mem[init_i] = 16'd0;
        rdata_a = 16'd0;
        rdata_b = 16'd0;
    end

    always @(posedge clk) begin
        if (we_a)
            mem[addr_a] <= wdata_a;
        rdata_a <= mem[addr_a];
    end

    always @(posedge clk) begin
        if (we_b)
            mem[addr_b] <= wdata_b;
        rdata_b <= mem[addr_b];
    end

endmodule