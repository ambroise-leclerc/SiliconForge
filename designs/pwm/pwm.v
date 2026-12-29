// A LED that breathes on a Sipeed Tang Nano 4K: its brightness is set by the width of a pulse repeated 824 times a
// second (27 MHz / 2^15), and that width goes up then down in 255 steps, one a pulse: 0.62 s for a breath. The key
// held down holds the width where it is.
module pwm(
    input  wire clk,
    input  wire key,
    output wire led
);
    reg [14:0] phase  = 15'd0;  // Where the pulse is in its period
    reg [7:0]  width  = 8'd0;   // 0 (dark) to 255 (lit 255/256 of the time)
    reg        rising = 1'b1;

    always @(posedge clk) begin
        phase <= phase + 15'd1;
        if (phase == 15'h7FFF && key) begin
            if (rising) begin
                width <= width + 8'd1;
                if (width == 8'd254) rising <= 1'b0;
            end else begin
                width <= width - 8'd1;
                if (width == 8'd1) rising <= 1'b1;
            end
        end
    end

    assign led = phase[14:7] < width;
endmodule
