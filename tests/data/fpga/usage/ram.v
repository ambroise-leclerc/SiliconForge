// A synchronous memory of 1024 bytes and a counter: once synthesized for a Gowin chip, a block RAM, registers and
// adders. Its report of use is ram.json:
//   yosys -q -p "read_verilog ram.v; synth_gowin -top ram; tee -q -o ram.json stat -json"
module ram(input wire clk, input wire we, input wire [9:0] addr, input wire [7:0] din, output reg [7:0] dout, output wire [7:0] count);
    reg [7:0] cells [0:1023];
    reg [7:0] counter = 8'd0;
    always @(posedge clk) begin
        if (we) cells[addr] <= din;
        dout <= cells[addr];
        counter <= counter + 8'd1;
    end
    assign count = counter;
endmodule
