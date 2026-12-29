// The primitives of the Gowin families that SiliconForge models (#344), as modules of generic cells: a design that
// instantiates one runs it as it runs its own modules. Their ports are those of the Gowin primitives of the same name.
// Made a netlist by Yosys, the `tribuf` pass making tristate buffers of the pins that are released:
//   yosys -q -p "read_verilog gowin.v; proc; tribuf; opt_clean; write_json gowin.json"
// A primitive that is not here is refused when a design instantiates it.

// An input buffer: the pad to the fabric.
module IBUF(input wire I, output wire O);
    assign O = I;
endmodule

// An output buffer: the fabric to the pad.
module OBUF(input wire I, output wire O);
    assign O = I;
endmodule

// An output buffer that is released while OEN is high.
module TBUF(input wire I, input wire OEN, output wire O);
    assign O = OEN ? 1'bz : I;
endmodule

// A bidirectional buffer: the pad IO is driven with I while OEN is low, released while it is high; O is what the pad
// shows.
module IOBUF(input wire I, input wire OEN, output wire O, inout wire IO);
    assign IO = OEN ? 1'bz : I;
    assign O  = IO;
endmodule
