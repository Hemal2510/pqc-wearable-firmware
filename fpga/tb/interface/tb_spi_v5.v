`timescale 1ns/1ps
`include "params.vh"
module tb_new;
    parameter integer RLAT = 1;            // RAM read latency of the stub (clk cycles)
`include "tb_common.vh"

    wire ext_we; wire [`ADDR_WIDTH-1:0] ext_addr; wire [15:0] ext_wdata;
    wire [15:0] ext_rdata;
    wire start_pulse, start_inv_pulse, soft_rst_pulse;

    // ---- stub for coeff_ram + controller: sync RAM with RLAT cycles of read latency ----
    reg [15:0] mem [0:255];
    reg [15:0] rp [0:3];
    integer ri;
    always @(posedge clk) begin
        if (ext_we) mem[ext_addr] <= ext_wdata;
        rp[0] <= mem[ext_addr];
        for (ri = 1; ri < 4; ri = ri + 1) rp[ri] <= rp[ri-1];
    end
    assign ext_rdata = rp[RLAT-1];

    reg busy = 1'b0, done = 1'b0; integer cnt = 0;
    integer n_start = 0, n_soft = 0, n_we = 0;
    always @(posedge clk) begin
        if (start_pulse | start_inv_pulse) begin busy <= 1'b1; done <= 1'b0; cnt <= 0; n_start <= n_start + 1; end
        else if (soft_rst_pulse) begin busy <= 1'b0; done <= 1'b0; n_soft <= n_soft + 1; end
        else if (busy) begin cnt <= cnt + 1; if (cnt == 3000) begin busy <= 1'b0; done <= 1'b1; end end
        if (ext_we) n_we <= n_we + 1;
    end

    spi_slave #(.RD_LAT(4)) dut(.clk(clk), .rst(rst), .sclk(sclk), .cs_n(cs_n), .mosi(mosi), .miso(miso),
        .ext_we(ext_we), .ext_addr(ext_addr), .ext_wdata(ext_wdata), .ext_rdata(ext_rdata),
        .start_pulse(start_pulse), .start_inv_pulse(start_inv_pulse), .soft_rst_pulse(soft_rst_pulse),
        .busy_i(busy), .done_i(done));

    // ---------- helpers ----------
    reg [15:0] gold [0:255];
    integer rates [0:6];
    integer r, k, i, okw, okr, okb, okbw, oks, okf, fails, total_fail;
    reg [15:0] v, got;

    task burst_write_all(input integer start);
        integer j;
        begin
            txb[0] = 8'h06; txb[1] = start;
            for (j = 0; j < 256; j = j + 1) begin
                txb[2+2*j] = gold[(start+j) % 256][15:8];
                txb[3+2*j] = gold[(start+j) % 256][7:0];
            end
            spi_frame(2 + 512);
        end
    endtask

    task burst_read_all(input integer start);
        integer j;
        begin
            txb[0] = 8'h07; txb[1] = start; txb[2] = 8'h00;
            for (j = 0; j < 512; j = j + 1) txb[3+j] = 8'h00;
            spi_frame(3 + 512);
        end
    endtask

    integer seed, dummy;
    initial begin
        seed = 1; if ($value$plusargs("seed=%d", seed)) dummy = $urandom(seed);
        rates[0]=4000; rates[1]=2000; rates[2]=1000; rates[3]=750; rates[4]=500; rates[5]=400; rates[6]=333;
        total_fail = 0;
        for (i = 0; i < 256; i = i + 1) mem[i] = 16'h0000;
        #1000 rst = 1'b0; #1000;
        $display("NEW v5 slave, RAM latency %0d, 12 MHz FPGA clock:", RLAT);
        for (r = 0; r < 7; r = r + 1) begin
            SCLK_PERIOD_NS = rates[r];
            okr = 0; okb = 0; okbw = 0; oks = 0; okf = 0; okw = 0;
            txb[0] = 8'h0F; spi_frame(1); #2000;          // soft reset clears the stub's busy/done

            // legacy single write + read
            for (k = 0; k < 16; k = k + 1) begin
                v = ($urandom & 16'h0FFF);
                txb[0]=8'h01; txb[1]=k*13; txb[2]=v[15:8]; txb[3]=v[7:0]; spi_frame(4);
                if (mem[k*13] === v) okw = okw + 1;
                txb[0]=8'h02; txb[1]=k*13; txb[2]=0; txb[3]=0; spi_frame(4);
                if ({rxb[2], rxb[3]} === v) okr = okr + 1;
            end

            // burst write 256 words from a random start (tests wrap-around), check RAM directly
            for (i = 0; i < 256; i = i + 1) gold[i] = ($urandom & 16'h0FFF);
            for (i = 0; i < 256; i = i + 1) mem[i] = 16'hDEAD;
            burst_write_all(37);
            for (i = 0; i < 256; i = i + 1) if (mem[(37+i)%256] === gold[(37+i)%256]) okbw = okbw + 1;

            // burst read all back
            burst_read_all(37);
            for (i = 0; i < 256; i = i + 1)
                if ({rxb[3+2*i], rxb[4+2*i]} === gold[(37+i)%256]) okb = okb + 1;

            // status: legacy and fast, idle then after START
            txb[0]=8'h04; txb[1]=0; spi_frame(2); if (rxb[1] === 8'h00) oks = oks + 1;
            txb[0]=8'h08; txb[1]=0; txb[2]=0; spi_frame(3); if (rxb[2] === 8'h00) okf = okf + 1;
            txb[0]=8'h03; spi_frame(1);
            txb[0]=8'h08; txb[1]=0; txb[2]=0; spi_frame(3); if (rxb[2] === 8'h02) okf = okf + 1;      // busy
            #400000;                               // let the 250 us fake core finish
            txb[0]=8'h08; txb[1]=0; txb[2]=0; spi_frame(3); if (rxb[2] === 8'h01) okf = okf + 1;      // done
            txb[0]=8'h04; txb[1]=0; spi_frame(2); if (rxb[1] === 8'h01) oks = oks + 1;

            fails = (okw != 16) + ((okr != 16) && (rates[r] >= 500)) + (okbw != 256) + (okb != 256) + (oks != 2) + (okf != 3);
            total_fail = total_fail + fails;
            $display("  SCLK %4d kHz | legacy wr %2d/16 rd %2d/16%s | burst wr %3d/256 rd %3d/256 | status %0d/2 fast %0d/3 | %s",
                     1000000/rates[r], okw, okr, (okr != 16) ? " (legacy read limit, expected)" : "",
                     okbw, okb, oks, okf, fails ? "FAIL" : "PASS");
        end

        // ---------- abort tests: cut a frame at every byte and bit position, then use the slave ----------
        SCLK_PERIOD_NS = 2000.0;
        fails = 0;
        for (k = 0; k < 24; k = k + 1) begin
            for (i = 0; i < 8; i = i + 1) begin
                // a burst write that is cut short
                for (r = 0; r < 256; r = r + 1) mem[r] = 16'hA5A5;
                txb[0]=8'h06; txb[1]=8'h10;
                for (r = 0; r < 64; r = r + 1) begin txb[2+2*r] = 8'h12; txb[3+2*r] = 8'h34; end
                n_we = 0;
                spi_frame_x(k, i);
                // words completed must be exactly floor((bytes_fully_sent-2)/2) and nothing more
                if (n_we !== ((k >= 2) ? (k-2)/2 : 0)) begin
                    fails = fails + 1;
                    $display("  ABORT write k=%0d bits=%0d: %0d words written, expected %0d", k, i, n_we, (k>=2)?(k-2)/2:0);
                end
                // a burst read that is cut short, then the slave must still work
                txb[0]=8'h07; txb[1]=8'h00; for (r = 2; r < 40; r = r + 1) txb[r] = 8'h00;
                spi_frame_x(k, i);
                // now a full legacy write+read must be fine
                v = ($urandom & 16'h0FFF);
                txb[0]=8'h01; txb[1]=8'h55; txb[2]=v[15:8]; txb[3]=v[7:0]; spi_frame(4);
                txb[0]=8'h02; txb[1]=8'h55; txb[2]=0; txb[3]=0; spi_frame(4);
                if (mem[8'h55] !== v || {rxb[2], rxb[3]} !== v) begin
                    fails = fails + 1;
                    $display("  ABORT k=%0d bits=%0d: slave not usable afterwards (mem %h read %h exp %h)", k, i, mem[8'h55], {rxb[2],rxb[3]}, v);
                end
            end
        end
        total_fail = total_fail + fails;
        $display("  abort test (cut at 24 byte x 8 bit positions, SCLK 500 kHz): %0d failures", fails);

        // ---------- soft reset ----------
        n_soft = 0; txb[0] = 8'h0F; spi_frame(1);
        #500;
        $display("  soft reset command: %0d pulse(s) seen (expect 1)", n_soft);
        if (n_soft !== 1) total_fail = total_fail + 1;

        if (total_fail) $fatal(1, "TOTAL: %0d FAILURES", total_fail); else $display("TOTAL: ALL PASS");
        $finish;
    end
endmodule