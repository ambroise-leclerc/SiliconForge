// A LED that blinks, as on a Sipeed Tang Nano 4K: its 27 MHz clock divided by a 24-bit counter, whose top bit is the
// LED (a period of 0.62 s). The key held down holds the counter at zero.
module blink(
    input  wire clk,
    input  wire key,
    output wire led
);
    reg [23:0] counter = 24'd0;
    always @(posedge clk)
        if (!key) counter <= 24'd0;
        else counter <= counter + 24'd1;
    assign led = counter[23];
endmodule
