// A LED that blinks: a counter divides the clock, its top bit is the LED. `button` held low holds the counter at zero.
module blink #(parameter WIDTH = 4) (
    input  wire clk,
    input  wire button,
    output wire led,
    output wire [WIDTH-1:0] count
);
    reg [WIDTH-1:0] counter = 0;
    always @(posedge clk)
        if (!button) counter <= 0;
        else counter <= counter + 1'b1;
    assign led = counter[WIDTH-1];
    assign count = counter;
endmodule
