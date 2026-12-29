// Pins that are driven or released (#345): a bidirectional line as an I2C data line is, an output that is released,
// a bidirectional bus, and a counter of what the design reads on its own line. Made a netlist with the `tribuf` pass
// of Yosys, which turns `oe ? d : 1'bz` into a tristate buffer:
//   yosys -q -p "read_verilog tristate.v; hierarchy -check -top tristate; proc; tribuf; opt; memory -nomap; opt; write_json tristate.json"
module tristate(
    input  wire       clk,
    input  wire       oe,
    input  wire       d,
    inout  wire       sda,
    output wire       seen,
    output wire       q,
    output wire       q_seen,
    input  wire       bus_oe,
    inout  wire [1:0] bus,
    output reg  [3:0] lows = 4'd0
);
    assign sda  = oe ? d : 1'bz;
    assign seen = sda;
    assign q    = oe ? 1'b1 : 1'bz;
    assign q_seen = q;   // What the design reads of an output it releases: what it drives, 0 when released
    assign bus  = bus_oe ? {d, ~d} : 2'bzz;
    always @(posedge clk)
        if (!sda) lows <= lows + 4'd1;
endmodule
