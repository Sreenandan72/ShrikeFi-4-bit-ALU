// ShrikeFi | Renesas SLG47910 | Verilog-2001
// Use this entire file as main.v. Only the top module has physical pins.
// Mode 0, MSB first. Drive CS high between complete 7-byte transactions.
(* top *) module top (
    (* iopad_external_pin, clkbuf_inhibit *) input wire clk,
    (* iopad_external_pin *) output wire clk_en,
    (* iopad_external_pin *) input wire spi_sck,
    (* iopad_external_pin *) input wire spi_ss_n,
    (* iopad_external_pin *) input wire spi_mosi,
    (* iopad_external_pin *) output wire spi_miso,
    (* iopad_external_pin *) output wire spi_miso_oe
);
    assign clk_en = 1'b1;  // OSC_EN, use internal OSC_CLK (nominal 50 MHz)

    // Sample the slow SPI signals in one clock domain. The ESP uses 100 kHz.
    // sck_sync[2] remembers the previous synchronized value for edge detection.
    (* ASYNC_REG = "TRUE" *) reg [2:0] sck_sync;
    (* ASYNC_REG = "TRUE" *) reg [1:0] ss_sync, mosi_sync;
    always @(posedge clk) begin
        sck_sync  <= {sck_sync[1:0], spi_sck};
        ss_sync   <= {ss_sync[0], spi_ss_n};
        mosi_sync <= {mosi_sync[0], spi_mosi};
    end
    wire rising  = (sck_sync[2:1] == 2'b01);
    wire falling = (sck_sync[2:1] == 2'b10);

    reg [5:0]  bit_count;
    reg [15:0] request;
    reg [39:0] reply;
    wire [2:0] op = request[10:8];
    wire [3:0] a = request[7:4];
    wire [3:0] b = request[3:0];
    wire [3:0] y;
    wire c, br, z, n, v;
    alu4 core (.a(a), .b(b), .op(op), .y(y),
               .carry(c), .borrow(br), .zero(z), .negative(n), .overflow(v));

    wire [7:0] status = {3'b110, c, br, z, n, v};
    // Byte 1 = 0xA0 | op. Byte 2 = {A,B}. Then the master sends 5 zeros.
    // Return the operation and operands too, so a stale reply is detectable.
    wire [39:0] response = {5'b01011, op, a, b, ~y, y, status, ~status};
    assign spi_miso    = reply[39];
    assign spi_miso_oe = ~spi_ss_n;   // GPIO6_OE, release immediately on deselect

    // CS high is also the frame reset. The master holds it high at startup.
    // Count rising edges. Change data only after a falling edge.
    always @(posedge clk) begin
        if (ss_sync[1]) begin
            bit_count <= 6'd0;
            request   <= 16'd0;
            reply     <= 40'd0;
        end else if (rising) begin
            if (bit_count < 6'd16)
                request <= {request[14:0], mosi_sync[1]};
            if (bit_count < 6'd56)
                bit_count <= bit_count + 6'd1;
        end else if (falling) begin
            if (bit_count == 6'd16) begin
                // The final MOSI bit has settled before this falling edge.
                reply <= (request[15:11] == 5'b10100) ? response : 40'd0;
            end else if (bit_count > 6'd16) begin
                reply <= {reply[38:0], 1'b0};
            end
        end
    end
endmodule

// Combinational 4-bit datapath. ADD and SUB share one 5-bit addition.
// For subtraction, A + (~B) + 1 has a carry out exactly when A >= B.
module alu4 (
    input wire [3:0] a, b,
    input wire [2:0] op,
    output reg [3:0] y,
    output reg carry, borrow, overflow,
    output wire zero, negative
);
    wire sub = (op == 3'd1);
    wire [3:0] add_b = b ^ {4{sub}};
    wire [4:0] sum = {1'b0, a} + {1'b0, add_b} + {4'b0000, sub};
    assign zero     = (y == 4'd0);
    assign negative = y[3];

    always @* begin
        y        = 4'd0;
        carry    = 1'b0;
        borrow   = 1'b0;
        overflow = 1'b0;
        case (op)
            3'd0, 3'd1: begin                // ADD, SUB
                y        = sum[3:0];
                carry    = sum[4];
                borrow   = sub & ~sum[4];
                overflow = (a[3] == add_b[3]) && (sum[3] != a[3]);
            end
            3'd2: y = a & b;                 // AND
            3'd3: y = a | b;                 // OR
            3'd4: y = a ^ b;                 // XOR
            3'd5: y = ~a;                    // NOT A
            3'd6: begin                      // logical left shift by one
                y = {a[2:0], 1'b0};
                carry = a[3];
            end
            3'd7: begin                      // logical right shift by one
                y = {1'b0, a[3:1]};
                carry = a[0];
            end
            default: y = 4'd0;
        endcase
    end
endmodule
