`timescale 1ns/1ps
`include "params.vh"

module tb_ntt_top_spi;

    reg clk, rst;
    reg sclk, cs_n, mosi;
    wire miso;

    ntt_top dut (
        .clk(clk), .rst(rst),
        .sclk(sclk), .cs_n(cs_n), .mosi(mosi), .miso(miso)
    );

    // System clock: 10ns period (100 MHz), fast relative to SPI
    always #5 clk = ~clk;

    // ------------------------------------------------------------
    // SPI bit-bang master tasks (Mode 0: sample on rising, shift on
    // falling; here WE are the master driving sclk/mosi and sampling
    // miso, so: we change mosi before the rising edge, and sample
    // miso after the falling edge -- mirroring what a real nRF5340
    // SPIM peripheral in Mode 0 does).
    // ------------------------------------------------------------
    localparam SCLK_HALF_PERIOD = 500; // 1 MHz SPI clock (500ns half period)

    task spi_send_byte(input [7:0] data);
        integer i;
        begin
            for (i = 7; i >= 0; i = i - 1) begin
                mosi = data[i];
                #(SCLK_HALF_PERIOD);
                sclk = 1'b1;              // rising edge: slave samples mosi
                #(SCLK_HALF_PERIOD);
                sclk = 1'b0;              // falling edge: slave shifts miso
            end
        end
    endtask

    task spi_recv_byte(output [7:0] data);
        integer i;
        begin
            data = 8'd0;
            for (i = 7; i >= 0; i = i - 1) begin
                mosi = 1'b0;              // don't care, but keep defined
                #(SCLK_HALF_PERIOD);
                sclk = 1'b1;              // rising edge: slave latches/holds
                #(SCLK_HALF_PERIOD);
                data[i] = miso;           // sample miso (was placed on prior falling edge)
                sclk = 1'b0;              // falling edge: slave shifts next bit out
            end
        end
    endtask

    task spi_write_coeff(input [7:0] addr, input [15:0] wdata);
        begin
            cs_n = 1'b0;
            spi_send_byte(8'h01);            // CMD_WRITE_COEFF
            spi_send_byte(addr);
            spi_send_byte(wdata[15:8]);
            spi_send_byte(wdata[7:0]);
            cs_n = 1'b1;
            #(SCLK_HALF_PERIOD*2);           // CS high time between transactions
        end
    endtask

    task spi_read_coeff(input [7:0] addr, output [15:0] rdata);
        reg [7:0] hi, lo;
        begin
            cs_n = 1'b0;
            spi_send_byte(8'h02);            // CMD_READ_COEFF
            spi_send_byte(addr);
            spi_recv_byte(hi);
            spi_recv_byte(lo);
            cs_n = 1'b1;
            #(SCLK_HALF_PERIOD*2);
            rdata = {hi, lo};
        end
    endtask

    task spi_start;
        begin
            cs_n = 1'b0;
            spi_send_byte(8'h03);            // CMD_START
            cs_n = 1'b1;
            #(SCLK_HALF_PERIOD*2);
        end
    endtask

    task spi_read_status(output [7:0] status);
        begin
            cs_n = 1'b0;
            spi_send_byte(8'h04);            // CMD_READ_STATUS
            spi_recv_byte(status);
            cs_n = 1'b1;
            #(SCLK_HALF_PERIOD*2);
        end
    endtask

    // ------------------------------------------------------------
    // Golden vectors (reuse controller_vectors.txt: idx, input, expected)
    // ------------------------------------------------------------
    integer NUM_COEFFS = 256;
    reg [7:0]  vec_idx   [0:255];
    reg [15:0] vec_in    [0:255];
    reg [15:0] vec_out   [0:255];

    integer i, fd, scan_ret;
    reg [15:0] readback [0:255];
    reg [7:0]  status_byte;
    integer pass_count, fail_count;
    integer poll_count;

    initial begin
        clk = 0; rst = 1;
        sclk = 0; cs_n = 1; mosi = 0;
        pass_count = 0; fail_count = 0;

        fd = $fopen("controller_vectors.txt", "r");
        if (fd == 0) begin
            $display("ERROR: could not open controller_vectors.txt");
            $finish;
        end
        i = 0;
        while (!$feof(fd) && i < NUM_COEFFS) begin
            scan_ret = $fscanf(fd, "%d %d %d\n", vec_idx[i], vec_in[i], vec_out[i]);
            i = i + 1;
        end
        $fclose(fd);
        $display("Loaded %0d coefficient vectors", i);

        #50;
        rst = 0;
        #50;

        // --- Write all 256 coefficients over SPI ---
        for (i = 0; i < NUM_COEFFS; i = i + 1) begin
            spi_write_coeff(vec_idx[i][7:0], vec_in[i]);
        end
        $display("All 256 coefficients written via SPI");

        // --- Issue START ---
        spi_start;
        $display("START issued via SPI");

        // --- Poll status until done=1 ---
        poll_count = 0;
        status_byte = 8'd0;
        while (!status_byte[0] && poll_count < 2000) begin
            spi_read_status(status_byte);
            poll_count = poll_count + 1;
        end

        if (!status_byte[0]) begin
            $display("ERROR: done bit never set after %0d polls", poll_count);
            $finish;
        end
        $display("done=1 after %0d SPI status polls", poll_count);

        // --- Read back all 256 transformed coefficients ---
        for (i = 0; i < NUM_COEFFS; i = i + 1) begin
            spi_read_coeff(vec_idx[i][7:0], readback[i]);
        end

        // --- Compare ---
        for (i = 0; i < NUM_COEFFS; i = i + 1) begin
            if (readback[i] === vec_out[i]) begin
                pass_count = pass_count + 1;
            end else begin
                fail_count = fail_count + 1;
                $display("MISMATCH at idx %0d: got %0d, expected %0d", i, readback[i], vec_out[i]);
            end
        end

        $display("----------------------------------------------------");
        $display("tb_ntt_top_spi: %0d coefficients, %0d passed, %0d failed", NUM_COEFFS, pass_count, fail_count);
        if (fail_count == 0)
            $display("RESULT: ALL PASS");
        else
            $display("RESULT: FAILURES PRESENT");
        $display("----------------------------------------------------");

        $finish;
    end

endmodule