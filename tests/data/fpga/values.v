(* t1 = "hello ", t2 = "0101", t3 = "01 ", t4 = "  ", t5 = "x", t6 = "plain" *)
module probe(input wire clk, input wire [3:0] addr, input wire [7:0] din, input wire we, output reg [7:0] dout);
    wire [7:4] offs = din[7:4];
    wire [0:3] up = din[3:0];
    reg [7:0] mem [0:15];
    always @(posedge clk) begin if (we) mem[addr] <= din; dout <= mem[addr] ^ {offs, up}; end
endmodule
