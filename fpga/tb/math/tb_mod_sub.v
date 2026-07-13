`timescale 1ns/1ps
`include "params.vh"

module tb_mod_sub;

    reg  [`COEFF_WIDTH-1:0] a, b;
    wire [`COEFF_WIDTH-1:0] result;

    integer fd, scan_result, a_in, b_in, expected_r;
    integer test_count, pass_count, fail_count;

    mod_sub dut (.a(a), .b(b), .result(result));

    initial begin
        test_count = 0; pass_count = 0; fail_count = 0;

        fd = $fopen("mod_sub_vectors.txt", "r");
        if (fd == 0) begin
            $display("ERROR: could not open mod_sub_vectors.txt");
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
                    $display("FAIL  a=%0d b=%0d  expected=%0d  got=%0d", a_in, b_in, expected_r, result);
                end
            end
        end
        $fclose(fd);

        $display("----------------------------------------------------");
        $display("mod_sub testbench: %0d tests, %0d passed, %0d failed", test_count, pass_count, fail_count);
        if (fail_count == 0) $display("RESULT: ALL PASS");
        else $display("RESULT: FAILURES PRESENT");
        $display("----------------------------------------------------");
        $finish;
    end

endmodule