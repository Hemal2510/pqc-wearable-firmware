// Slots 0–2 hold y. Slots 7–18 hold A^T followed by t, in row order.
// Slots 3–6 receive the normal-domain inverse products.
module matrix_sequence (
    input wire clk, rst, start, core_busy, core_done,
    output reg busy, done, launch,
    output reg [7:0] op,
    output reg [4:0] dst, lhs, rhs
);
    localparam IDLE = 0, ISSUE = 1, ACCEPT = 2, WAIT_DONE = 3;
    reg [1:0] state, column;
    reg transforming;
    reg [4:0] row_slot, public_slot;

    always @* begin
        if (transforming) begin
            op = 1;
            dst = {3'b0, column};
            lhs = dst;
            rhs = 0;
        end else if (column == 3) begin
            op = 2;
            dst = row_slot;
            lhs = row_slot;
            rhs = 0;
        end else begin
            op = (column == 0) ? 3 : 5;
            dst = row_slot;
            lhs = public_slot;
            rhs = {3'b0, column};
        end
    end

    always @(posedge clk or posedge rst) begin
        if (rst) begin
            state <= IDLE;
            busy <= 0;
            done <= 0;
            launch <= 0;
            transforming <= 0;
            column <= 0;
            row_slot <= 3;
            public_slot <= 7;
        end else begin
            launch <= 0;
            done <= 0;
            case (state)
                IDLE: if (start) begin
                    busy <= 1;
                    transforming <= 1;
                    column <= 0;
                    row_slot <= 3;
                    public_slot <= 7;
                    state <= ISSUE;
                end
                ISSUE: begin
                    launch <= 1;
                    state <= ACCEPT;
                end
                ACCEPT: if (core_busy) state <= WAIT_DONE;
                WAIT_DONE: if (core_done) begin
                    if (!transforming && column == 3 && row_slot == 6) begin
                        busy <= 0;
                        done <= 1;
                        state <= IDLE;
                    end else begin
                        state <= ISSUE;
                        if (transforming && column == 2) begin
                            transforming <= 0;
                            column <= 0;
                        end else if (column == 3) begin
                            column <= 0;
                            row_slot <= row_slot + 1'b1;
                        end else begin
                            column <= column + 1'b1;
                            if (!transforming)
                                public_slot <= public_slot + 1'b1;
                        end
                    end
                end
                default: state <= IDLE;
            endcase
        end
    end
endmodule
