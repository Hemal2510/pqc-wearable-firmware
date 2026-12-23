`timescale 1ns/1ps
`include "params.vh"

module tb_spi_burst;
    reg clk = 0, rst = 1;
    reg sclk = 0, cs_n = 1, mosi = 0;
    wire miso;
    wire ext_we;
    wire [`ADDR_WIDTH-1:0] ext_addr;
    wire [15:0] ext_wdata;
    reg  [15:0] ext_rdata = 16'd0;
    wire start_pulse, start_inv_pulse;

    spi_slave dut (
        .clk(clk), .rst(rst), .sclk(sclk), .cs_n(cs_n), .mosi(mosi), .miso(miso),
        .ext_we(ext_we), .ext_addr(ext_addr), .ext_wdata(ext_wdata), .ext_rdata(ext_rdata),
        .start_pulse(start_pulse), .start_inv_pulse(start_inv_pulse),
        .busy_i(1'b0), .done_i(1'b0)
    );

    always #41.667 clk = ~clk;          // 12 MHz

    // behavioural RAM, 1-cycle synchronous read like coeff_ram
    reg [15:0] mem  [0:255];
    reg [15:0] gold [0:255];
    reg [15:0] got  [0:255];
    always @(posedge clk) begin
        if (ext_we) mem[ext_addr] <= ext_wdata;
        ext_rdata <= mem[ext_addr];
    end

    integer half;                        // SCLK half period, ns
    integer errors;

    task spi_byte(input [7:0] t, output [7:0] r);
        integer b;
        begin
            r = 8'd0;
            for (b = 7; b >= 0; b = b - 1) begin
                mosi = t[b];
                #(half);
                sclk = 1'b1;
                r = {r[6:0], miso};
                #(half);
                sclk = 1'b0;
            end
        end
    endtask

    task burst_write(input integer start, input integer n);
        integer i;
        reg [7:0] d;
        reg [15:0] w;
        begin
            cs_n = 1'b0; #400;
            spi_byte(8'h06, d);
            spi_byte(start[7:0], d);
            for (i = 0; i < n; i = i + 1) begin
                w = gold[(start + i) % 256];
                spi_byte(w[15:8], d);
                spi_byte(w[7:0],  d);
            end
            #400; cs_n = 1'b1; #1000;
        end
    endtask

    task burst_read(input integer start, input integer n);
        integer i;
        reg [7:0] d, h, l;
        begin
            cs_n = 1'b0; #400;
            spi_byte(8'h07, d);
            spi_byte(start[7:0], d);
            spi_byte(8'h00, d);                 // dummy / turnaround
            for (i = 0; i < n; i = i + 1) begin
                spi_byte(8'h00, h);
                spi_byte(8'h00, l);
                got[i] = {h, l};
            end
            #400; cs_n = 1'b1; #1000;
        end
    endtask

    task check_read(input integer start, input integer n, input [255:0] tag);
        integer i;
        begin
            for (i = 0; i < n; i = i + 1) begin
                if (got[i] !== gold[(start + i) % 256]) begin
                    errors = errors + 1;
                    if (errors < 10)
                        $display("  MISMATCH %0s half=%0d idx=%0d got=%h exp=%h",
                                 tag, half, i, got[i], gold[(start + i) % 256]);
                end
            end
        end
    endtask

    integer k;
    task run_all;
        reg [7:0] d, r2, r3;
        begin
            $display("--- SCLK half period = %0d ns ---", half);
            for (k = 0; k < 256; k = k + 1) mem[k] = 16'd0;

            // 1) full burst write -> check RAM contents directly
            burst_write(0, 256);
            for (k = 0; k < 256; k = k + 1)
                if (mem[k] !== gold[k]) begin
                    errors = errors + 1;
                    if (errors < 10) $display("  WRITE MISMATCH half=%0d addr=%0d mem=%h exp=%h", half, k, mem[k], gold[k]);
                end

            // 2) full burst read
            burst_read(0, 256);       check_read(0, 256, "full");
            // 3) partial from the middle
            burst_read(100, 20);      check_read(100, 20, "mid");
            // 4) wrap-around
            burst_read(250, 12);      check_read(250, 12, "wrap");

            // 5) legacy single-coefficient path regression (slow clock only)
            if (half >= 2000) begin
                cs_n = 1'b0; #400;
                spi_byte(8'h01, d); spi_byte(8'd5, d); spi_byte(8'h0A, d); spi_byte(8'hBC, d);
                #400; cs_n = 1'b1; #1000;
                if (mem[5] !== 16'h0ABC) begin errors = errors + 1; $display("  LEGACY WRITE FAIL"); end
                cs_n = 1'b0; #400;
                spi_byte(8'h02, d); spi_byte(8'd5, d); spi_byte(8'h00, r2); spi_byte(8'h00, r3);
                #400; cs_n = 1'b1; #1000;
                if ({r2, r3} !== 16'h0ABC) begin errors = errors + 1; $display("  LEGACY READ FAIL got=%h", {r2, r3}); end
                gold[5] = 16'h0ABC;
            end
        end
    endtask

    initial begin
        errors = 0;
        for (k = 0; k < 256; k = k + 1) begin
            mem[k]  = 16'd0;
            gold[k] = (k * 13 + 7) % 3329;
        end
        #1000 rst = 1'b0;
        #1000;
        half = 2000; run_all;     // 250 kHz
        half = 500;  run_all;     // 1 MHz
        half = 250;  run_all;     // 2 MHz
        if (errors == 0) $display("PASS: all burst tests");
        else             $fatal(1, "FAIL: %0d errors", errors);
        $finish;
    end
endmodule