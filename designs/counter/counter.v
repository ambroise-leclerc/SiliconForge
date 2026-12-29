// A binary counter on the six LEDs of a Sipeed Tang Nano 9K: it counts four times a second, from the 27 MHz clock of
// the board. The LEDs of that board are lit by a low pin, so the count is shown inverted: a lit LED is a 1. The key S1
// held down holds the count at zero; the key S2 held down stops it where it is.
module counter(
    input  wire       clk,
    input  wire       reset_n,
    input  wire       hold_n,
    output wire [5:0] led
);
    localparam [22:0] PERIOD = 23'd6_750_000;  // Clocks between two counts: 27 MHz / 4 Hz

    reg [22:0] divider = 23'd0;
    reg [5:0]  count   = 6'd0;

    wire tick = divider == PERIOD - 23'd1;

    always @(posedge clk)
        if (!reset_n) begin
            divider <= 23'd0;
            count   <= 6'd0;
        end else if (hold_n) begin
            divider <= tick ? 23'd0 : divider + 23'd1;
            if (tick) count <= count + 6'd1;
        end

    assign led = ~count;
endmodule
