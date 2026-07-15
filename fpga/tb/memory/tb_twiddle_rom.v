`timescale 1ns/1ps
`include "params.vh"

module tb_twiddle_rom;

    reg  [`TWIDDLE_ADDR_WIDTH-1:0] addr;
    wire [`COEFF_WIDTH-1:0]        w;

    integer fd, scan_result, addr_in, expected_w;
    integer test_count, pass_count, fail_count;

    twiddle_rom dut (
        .addr(addr),
        .w(w)
    );

    initial begin
        test_count = 0; pass_count = 0; fail_count = 0;

        fd = $fopen("twiddle_vectors.txt", "r");
        if (fd == 0) begin
            $display("ERROR: could not open twiddle_vectors.txt");
            $finish;
        end

        while (!$feof(fd)) begin
            scan_result = $fscanf(fd, "%d %d\n", addr_in, expected_w);
            if (scan_result == 2) begin
                test_count = test_count + 1;
                addr = addr_in[`TWIDDLE_ADDR_WIDTH-1:0];
                #5;
                if (w === expected_w[`COEFF_WIDTH-1:0]) begin
                    pass_count = pass_count + 1;
                end else begin
                    fail_count = fail_count + 1;
                    $display("FAIL  addr=%0d  expected=%0d  got=%0d", addr_in, expected_w, w);
                end
            end
        end
        $fclose(fd);

        $display("----------------------------------------------------");
        $display("twiddle_rom testbench: %0d tests, %0d passed, %0d failed",
                  test_count, pass_count, fail_count);
        if (fail_count == 0) $display("RESULT: ALL PASS");
        else $display("RESULT: FAILURES PRESENT");
        $display("----------------------------------------------------");
        $finish;
    end

endmodule