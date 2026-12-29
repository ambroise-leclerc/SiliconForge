// The digits 0 to 9 on a 7-segment display wired to a Sipeed Tang Nano 4K: one digit every half second, from the
// 27 MHz clock of the board. A segment is lit by a high pin (a common-cathode display). The key held down holds the
// digit shown.
module segments(
    input  wire       clk,
    input  wire       key,
    output reg  [6:0] segment   // The segments a (bit 0) to g (bit 6)
);
    localparam [23:0] PERIOD = 24'd13_500_000;  // Clocks a digit lasts: 27 MHz / 2 Hz

    reg [23:0] divider = 24'd0;
    reg [3:0]  digit   = 4'd0;

    wire tick = divider == PERIOD - 24'd1;

    always @(posedge clk)
        if (key) begin
            divider <= tick ? 24'd0 : divider + 24'd1;
            if (tick) digit <= digit == 4'd9 ? 4'd0 : digit + 4'd1;
        end

    always @*
        case (digit)       //   gfedcba
            4'd0:    segment = 7'b0111111;
            4'd1:    segment = 7'b0000110;
            4'd2:    segment = 7'b1011011;
            4'd3:    segment = 7'b1001111;
            4'd4:    segment = 7'b1100110;
            4'd5:    segment = 7'b1101101;
            4'd6:    segment = 7'b1111101;
            4'd7:    segment = 7'b0000111;
            4'd8:    segment = 7'b1111111;
            4'd9:    segment = 7'b1101111;
            default: segment = 7'b0000000;
        endcase
endmodule
