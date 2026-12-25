    function [15:0] crc_byte(input [15:0] crc, input [7:0] value);
        reg [15:0] c;
        integer i;
        begin
            c = crc ^ {value, 8'b0};
            for (i = 0; i < 8; i = i + 1)
                c = c[15] ? (c << 1) ^ 16'h1021 : c << 1;
            crc_byte = c;
        end
    endfunction

    task send(input integer size, input corrupt);
        reg [15:0] crc;
        integer i;
        begin
            seq = seq + 1'b1;
            txb[1] = seq;
            crc = 16'hffff;
            for (i = 0; i < size - 2; i = i + 1)
                crc = crc_byte(crc, txb[i]);
            {txb[size - 2], txb[size - 1]} = crc ^ corrupt;
            spi_frame(size);
        end
    endtask

    task wait_status(input [7:0] error, input [3:0] flags);
        integer poll;
        begin : polling
            for (poll = 0; poll < 300; poll = poll + 1) begin
                txb[0] = 8'h13;
                spi_frame(6);
                if (rxb[2] !== 8'ha5 || rxb[3] !== seq || rxb[5] !== error)
                    $fatal(1, "status sequence=%0d flags=%h got error=%0d expected=%0d",
                           seq, rxb[4], rxb[5], error);
                if (!(rxb[4] & 8'h0a)) begin
                    if (rxb[4][3:0] != flags)
                        $fatal(1, "status flags %h expected %h", rxb[4], flags);
                    disable polling;
                end
            end
            $fatal(1, "status timeout");
        end
    endtask

    task load(input integer slot, input integer offset, input corrupt);
        integer i;
        reg [11:0] a, b;
        begin
            txb[0] = 8'h17;
            txb[2] = slot | (slot >= 7 ? 8'h80 : 0);
            txb[3] = 1;
            txb[4] = 0;
            for (i = 0; i < 128; i = i + 1) begin
                a = vector[offset + 2*i];
                b = vector[offset + 2*i + 1];
                txb[5 + 3*i] = a[7:0];
                txb[6 + 3*i] = {b[3:0], a[11:8]};
                txb[7 + 3*i] = b[11:4];
            end
            send(391, corrupt);
            wait_status(corrupt ? 1 : 0, 4);
        end
    endtask
