// Included inside a testbench module. SPI master = nRF-like: mode 0, MSB first,
// MOSI changes on the falling edge, MISO sampled on the rising edge, no gap
// between bytes inside one CS frame.
reg clk = 1'b0;
reg rst = 1'b1;
always #41.6667 clk = ~clk;              // 12 MHz

reg sclk = 1'b0, cs_n = 1'b1, mosi = 1'b0;
wire miso;

real SCLK_PERIOD_NS = 4000.0;
reg [7:0] txb [0:2047];
reg [7:0] rxb [0:2047];

// Send nbytes full bytes plus nbits extra bits, then raise CS (nbits=0: normal frame)
task spi_frame_x(input integer nbytes, input integer nbits);
    integer i, b, nb;
    reg [7:0] t, r;
    real half;
    begin
        half = SCLK_PERIOD_NS / 2.0;
        #(1 + ($urandom % 83));            // random phase against the 12 MHz clock
        cs_n = 1'b0;
        #1000;                              // CS setup (1 us)
        for (i = 0; i < nbytes + (nbits ? 1 : 0); i = i + 1) begin
            t = txb[i]; r = 8'h00;
            nb = (i < nbytes) ? 8 : nbits;
            for (b = 7; b > 7 - nb; b = b - 1) begin
                mosi = t[b];
                #(half);
                sclk = 1'b1;
                r[b] = miso;               // master samples MISO on the rising edge
                #(half);
                sclk = 1'b0;
            end
            rxb[i] = r;
        end
        #200;
        cs_n = 1'b1;
        #1000;                              // CS gap (1 us)
    end
endtask

task spi_frame(input integer nbytes);
    begin spi_frame_x(nbytes, 0); end
endtask
