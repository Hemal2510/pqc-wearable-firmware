`timescale 1ns/1ps
`include "params.vh"

// ---------------------------------------------------------------------
// tb_mod_mult
// ---------------------------------------------------------------------
// Reads (a, b, expected_r) triples from mod_mult_vectors.txt and checks
// that mod_mult.v produces a*b mod Q correctly. Purely combinational
// DUT (mod_mult -> barrett_reduce, both combinational), so no clock
// needed -- drive inputs, wait for settle, compare.
//
// Run (from fpga/tb/math, after copying mod_mult_vectors.txt there):
//   iverilog -o tb_mod_mult.vvp -I ../../rtl tb_mod_mult.v ../../rtl/math/mod_mult.v ../../rtl/math/barrett_reduce.v
//   vvp tb_mod_mult.vvp
// ---------------------------------------------------------------------

module tb_mod_mult;

    reg  [`COEFF_WIDTH-1:0] a, b;
    wire [`COEFF_WIDTH-1:0] result;

    integer fd;
    integer scan_result;
    integer a_in, b_in, expected_r;
    integer test_count, pass_count, fail_count;

    mod_mult dut (
        .a(a),
        .b(b),
        .result(result)
    );

    initial begin
        test_count = 0;
        pass_count = 0;
        fail_count = 0;

        fd = $fopen("mod_mult_vectors.txt", "r");
        if (fd == 0) begin
            $display("ERROR: could not open mod_mult_vectors.txt");
            $finish;
        end

        while (!$feof(fd)) begin
            scan_result = $fscanf(fd, "%d %d %d\n", a_in, b_in, expected_r);
            if (scan_result == 3) begin
                test_count = test_count + 1;
                a = a_in[`COEFF_WIDTH-1:0];
                b = b_in[`COEFF_WIDTH-1:0];
                #5;

                if (result === expected_r[`COEFF_WIDTH-1:0]) begin
                    pass_count = pass_count + 1;
                end else begin
                    fail_count = fail_count + 1;
                    $display("FAIL  a=%0d b=%0d  expected=%0d  got=%0d",
                              a_in, b_in, expected_r, result);
                end
            end
        end

        $fclose(fd);

        $display("----------------------------------------------------");
        $display("mod_mult testbench: %0d tests, %0d passed, %0d failed",
                  test_count, pass_count, fail_count);
        if (fail_count == 0)
            $display("RESULT: ALL PASS");
        else
            $display("RESULT: FAILURES PRESENT");
        $display("----------------------------------------------------");

        $finish;
    end

endmodule