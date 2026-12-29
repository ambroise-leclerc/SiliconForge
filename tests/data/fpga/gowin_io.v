// The I/O buffers of Gowin, instantiated by a design (#344): an input buffer, an output buffer, an output buffer that
// is released and a bidirectional one, as a line of an I2C bus is wired. The primitives are declared from the cells of
// Yosys and stay black boxes in the netlist: SiliconForge runs its own model of each.
//   yosys -q -p "read_verilog -lib +/gowin/cells_sim.v; read_verilog gowin_io.v; hierarchy -check -top gowin_io -purge_lib; proc; opt; write_json gowin_io.json"
// The `src` attributes of the primitives then hold the path of the Yosys of the machine: they are shortened to
// "+/gowin/cells_sim.v" in the netlist kept here.
module gowin_io(
    input  wire pad_in,
    input  wire release_n,
    output wire pad_out,
    output wire pad_tri,
    inout  wire pad_io,
    output wire io_seen
);
    wire in, seen;
    IBUF  ibuf (.I(pad_in), .O(in));
    OBUF  obuf (.I(~in), .O(pad_out));
    TBUF  tbuf (.I(in), .OEN(release_n), .O(pad_tri));
    IOBUF iobuf(.I(1'b0), .OEN(in), .O(seen), .IO(pad_io));  // Open drain: pulled low while `in` is low
    assign io_seen = seen;
endmodule
