`timescale 1ns/1ps
`include "params.vh"

// ---------------------------------------------------------------------
// tb_butterfly
// ---------------------------------------------------------------------
// Verifies butterfly.v against golden (a, b, w -> a_out, b_out) vectors.
// This is the first testbench checking a module that itself instantiates
// three other modules (mod_mult, mod_add, mod_sub) -- if this passes,
// it confirms both the butterfly's own wiring AND that composing
// already-verified primitives together didn't introduce a connection
// mistake (swapped ports, wrong signal, etc).
// ---------------------------------------------------------------------

module tb_butterfly;

    reg  [`COEFF_WIDTH-1:0] a, b, w;
    wire [`COEFF_WIDTH-1:0] a_out, b_out;

    integer fd, scan_result;
    integer a_in, b_in, w_in, expected_a_out, expected_b_out;
    integer test_count, pass_count, fail_count;

    butterfly dut (
        .a(a), .b(b), .w(w),
        .a_out(a_out), .b_out(b_out)
    );

    initial begin
        test_count = 0; pass_count = 0; fail_count = 0;

        fd = $fopen("butterfly_vectors.txt", "r");
        if (fd == 0) begin
            $display("ERROR: could not open butterfly_vectors.txt");
            $finish;
        end

        while (!$feof(fd)) begin
            scan_result = $fscanf(fd, "%d %d %d %d %d\n",
                                   a_in, b_in, w_in, expected_a_out, expected_b_out);
            if (scan_result == 5) begin
                test_count = test_count + 1;
                a = a_in[`COEFF_WIDTH-1:0];
                b = b_in[`COEFF_WIDTH-1:0];
                w = w_in[`COEFF_WIDTH-1:0];
                #5;

                if (a_out === expected_a_out[`COEFF_WIDTH-1:0] &&
                    b_out === expected_b_out[`COEFF_WIDTH-1:0]) begin
                    pass_count = pass_count + 1;
                end else begin
                    fail_count = fail_count + 1;
                    $display("FAIL  a=%0d b=%0d w=%0d  expected=(%0d,%0d)  got=(%0d,%0d)",
                              a_in, b_in, w_in, expected_a_out, expected_b_out, a_out, b_out);
                end
            end
        end
        $fclose(fd);

        $display("----------------------------------------------------");
        $display("butterfly testbench: %0d tests, %0d passed, %0d failed",
                  test_count, pass_count, fail_count);
        if (fail_count == 0) $display("RESULT: ALL PASS");
        else $display("RESULT: FAILURES PRESENT");
        $display("----------------------------------------------------");
        $finish;
    end

endmodule