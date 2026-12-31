// The Verilog twin of vhdl_twin.vhd: what a design written in VHDL commonly holds, said in Verilog so that Icarus
// Verilog gives its reference trace. The netlist GHDL makes of the VHDL source replays that trace (#299).
// A memory written and read at the clock, a table, an entity instantiated twice with a generic, a state machine reset
// without a clock, a signed comparison.
module stage #(parameter STEP = 1) (
    input  wire       clk,
    input  wire       enable,
    output wire [7:0] value
);
    reg [7:0] count = 8'd0;
    always @(posedge clk)
        if (enable) count <= count + STEP;
    assign value = count;
endmodule

module vhdl_twin(
    input  wire       clk,
    input  wire       reset,
    input  wire       we,
    input  wire [3:0] addr,
    input  wire [7:0] din,
    output wire [7:0] dout,
    output wire [7:0] rom,
    output wire [7:0] sum,
    output wire [1:0] state,
    output wire       less
);
    integer i;
    reg [7:0] ram [0:15];
    initial for (i = 0; i < 16; i = i + 1) ram[i] = 8'd0;
    reg [7:0] words [0:7];
    initial begin
        words[0] = 8'h48; words[1] = 8'h65; words[2] = 8'h6c; words[3] = 8'h6c;
        words[4] = 8'h6f; words[5] = 8'h2c; words[6] = 8'h20; words[7] = 8'h21;
    end
    reg [7:0] dout_r = 8'd0;
    reg [7:0] rom_r  = 8'd0;
    wire [7:0] a, b;

    stage #(.STEP(1)) first  (.clk(clk), .enable(1'b1), .value(a));
    stage #(.STEP(3)) second (.clk(clk), .enable(we),   .value(b));
    assign sum  = a + b;
    assign less = $signed(din) < -8'sd3;

    // The read sees the word as it was before a write at the same edge.
    always @(posedge clk) begin
        if (we) ram[addr] <= din;
        dout_r <= ram[addr];
        rom_r  <= words[addr[2:0]];
    end
    assign dout = dout_r;
    assign rom  = rom_r;

    localparam IDLE = 2'd0, LOAD = 2'd1, RUN = 2'd2, DONE = 2'd3;
    reg [1:0] current = IDLE;
    always @(posedge clk or posedge reset)
        if (reset) current <= IDLE;
        else case (current)
            IDLE: if (we) current <= LOAD;
            LOAD: current <= RUN;
            RUN:  if (addr == 4'd15) current <= DONE;
            DONE: current <= IDLE;
        endcase
    assign state = current;
endmodule
