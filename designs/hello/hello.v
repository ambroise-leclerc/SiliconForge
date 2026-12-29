// "Hello, FPGA!" on a serial line, as a microcontroller would print it: 115200 baud, 8 data bits, no parity, from the
// 27 MHz clock of a Sipeed Tang Nano 4K. The message is read from a ROM, a character at a time; the LED changes at each
// message, four times a second. The key held down lets the message in progress end and starts no other.
module hello(
    input  wire clk,
    input  wire key,
    output wire tx,
    output reg  led = 1'b0
);
    localparam [7:0]  CLOCKS_PER_BIT = 8'd234;    // 27 MHz / 115200 = 234.4: 115385 baud, 0.16 % fast
    localparam [3:0]  LENGTH         = 4'd14;
    localparam [14:0] GAP            = 15'd28000; // Bit times between two messages: 0.24 s

    reg [7:0] message [0:15];
    initial begin
        message[0]  = "H";  message[1]  = "e";  message[2]  = "l";  message[3]  = "l";
        message[4]  = "o";  message[5]  = ",";  message[6]  = " ";  message[7]  = "F";
        message[8]  = "P";  message[9]  = "G";  message[10] = "A";  message[11] = "!";
        message[12] = 8'h0D; message[13] = 8'h0A; message[14] = 8'h00; message[15] = 8'h00;
    end

    reg [7:0]  divider   = 8'd0;      // Clocks of the bit on the line
    reg [9:0]  frame     = 10'h3FF;   // Stop, eight data bits, start: the line shows its lowest bit
    reg [3:0]  bits      = 4'd0;      // Bits of the frame still to come
    reg [3:0]  character = 4'd0;      // The next character of the message
    reg [14:0] gap       = 15'd0;

    wire tick = divider == CLOCKS_PER_BIT - 8'd1;

    always @(posedge clk) begin
        divider <= tick ? 8'd0 : divider + 8'd1;
        if (tick) begin
            if (bits != 4'd0) begin
                frame <= {1'b1, frame[9:1]};
                bits  <= bits - 4'd1;
            end else if (character != LENGTH) begin
                // The key is low while it is held: a message begun goes on, none begins.
                if (key || character != 4'd0) begin
                    frame     <= {1'b1, message[character], 1'b0};
                    bits      <= 4'd10;
                    character <= character + 4'd1;
                end
            end else if (gap == GAP) begin
                gap       <= 15'd0;
                character <= 4'd0;
                led       <= ~led;
            end else
                gap <= gap + 15'd1;
        end
    end

    assign tx = frame[0];
endmodule
