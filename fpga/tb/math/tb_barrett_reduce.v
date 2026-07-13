`timescale 1ns/1ps
`include "params.vh"

module tb_barrett_reduce;

    reg  [`PROD_WIDTH-1:0]  x;
    wire [`COEFF_WIDTH-1:0] r;

    integer fd;
    integer scan_result;
    integer x_in;
    integer expected_r;
    integer test_count;
    integer pass_count;
    integer fail_count;

    barrett_reduce dut (
        .x(x),
        .r(r)
    );

    initial begin
        test_count = 0;
        pass_count = 0;
        fail_count = 0;

        fd = $fopen("barrett_vectors.txt", "r");
        if (fd == 0) begin
            $display("ERROR: could not open barrett_vectors.txt");
            $finish;
        end

        while (!$feof(fd)) begin
            scan_result = $fscanf(fd, "%d %d\n", x_in, expected_r);
            if (scan_result == 2) begin
                test_count = test_count + 1;
                x = x_in[`PROD_WIDTH-1:0];
                #5;

                if (r === expected_r[`COEFF_WIDTH-1:0]) begin
                    pass_count = pass_count + 1;
                end else begin
                    fail_count = fail_count + 1;
                    $display("FAIL  x=%0d  expected=%0d  got=%0d",
                              x_in, expected_r, r);
                end
            end
        end

        $fclose(fd);

        $display("----------------------------------------------------");
        $display("barrett_reduce testbench: %0d tests, %0d passed, %0d failed",
                  test_count, pass_count, fail_count);
        if (fail_count == 0)
            $display("RESULT: ALL PASS");
        else
            $display("RESULT: FAILURES PRESENT");
        $display("----------------------------------------------------");

        $finish;
    end

endmodule