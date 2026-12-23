`timescale 1ns/1ps
module tb_ntt_top_spi #(parameter integer PIPELINED = 0, CLK_DIV_BIT = 1);
    reg clk48 = 0;
    always #10.4167 clk48 = ~clk48;

    reg sclk = 0, cs_n = 1, mosi = 0;
    wire miso, done_irq;
    ntt_top #(.GUARDED(0), .PIPELINED(PIPELINED), .CLK_DIV_BIT(CLK_DIV_BIT)) dut (.clk48(clk48), .rst(1'b1), .sclk(sclk), .cs_n(cs_n),
                 .mosi(mosi), .miso(miso), .done_irq(done_irq));

    reg [15:0] input_poly [0:255];
    reg [15:0] transformed [0:255];
    reg [7:0] ignored, hi, lo;
    integer fd, index, i, mode;

    task exchange(input [7:0] tx, output reg [7:0] rx);
        integer bit_index;
        begin
            for (bit_index = 7; bit_index >= 0; bit_index = bit_index - 1) begin
                mosi = tx[bit_index];
                #500;
                sclk = 1;
                rx[bit_index] = miso;
                #500;
                sclk = 0;
            end
        end
    endtask

    task select_slave;
        begin cs_n = 0; #1000; end
    endtask

    task deselect_slave;
        begin #1000; cs_n = 1; #1000; end
    endtask

    task transform(input [7:0] command);
        integer wait_cycles;
        begin
            select_slave;
            exchange(command, ignored);
            deselect_slave;
            if (done_irq !== 1'b0) $fatal(1, "Stale DONE after START");
            wait_cycles = 0;
            while (done_irq !== 1'b1 && wait_cycles < 4000) begin
                @(posedge clk48);
                repeat (3) @(posedge clk48);
                wait_cycles = wait_cycles + 1;
            end
            if (done_irq !== 1'b1) $fatal(1, "Transform never completed");
        end
    endtask

    task check_poly(input inverse, input burst);
        integer k;
        reg [15:0] expected;
        begin
            if (burst) begin
                select_slave;
                exchange(8'h07, ignored);
                exchange(8'h00, ignored);
                exchange(8'h00, ignored);
            end
            for (k = 0; k < 256; k = k + 1) begin
                if (!burst) begin
                    select_slave;
                    exchange(8'h02, ignored);
                    exchange(k[7:0], ignored);
                end
                exchange(8'h00, hi);
                exchange(8'h00, lo);
                if (!burst) deselect_slave;
                expected = inverse ? input_poly[k] : transformed[k];
                if ({hi, lo} !== expected)
                    $fatal(1, "inverse=%0d burst=%0d coefficient=%0d got=%0d expected=%0d",
                           inverse, burst, k, {hi, lo}, expected);
            end
            if (burst) deselect_slave;
        end
    endtask

    initial begin
        fd = $fopen("controller_vectors.txt", "r");
        if (!fd) $fatal(1, "Missing forward reference vectors");
        for (i = 0; i < 256; i = i + 1)
            if ($fscanf(fd, "%d %d %d", index, input_poly[i], transformed[i]) != 3 ||
                index != i)
                $fatal(1, "Bad reference vector at coefficient %0d", i);
        $fclose(fd);

        #3000;
        for (mode = 0; mode < 2; mode = mode + 1) begin
            if (mode) begin
                select_slave;
                exchange(8'h06, ignored);
                exchange(8'h00, ignored);
            end
            for (i = 0; i < 256; i = i + 1) begin
                if (!mode) begin
                    select_slave;
                    exchange(8'h01, ignored);
                    exchange(i[7:0], ignored);
                end
                exchange(input_poly[i][15:8], ignored);
                exchange(input_poly[i][7:0], ignored);
                if (!mode) deselect_slave;
            end
            if (mode) deselect_slave;
            transform(8'h03);
            check_poly(0, mode[0]);
            transform(8'h05);
            check_poly(1, mode[0]);
        end
        $display("PASS: legacy and burst SPI, forward reference and resident inverse");
        $finish;
    end
endmodule
