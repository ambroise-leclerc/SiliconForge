// A PLL of a GW1NR-9 fed by its oscillator (#344), as a design without the crystal of the board does.
//   yosys -q -p "read_verilog -lib +/gowin/cells_sim.v +/gowin/cells_xtra_gw1n.v; read_verilog gowin_cascade.v; hierarchy -check -top gowin_cascade -purge_lib; proc; opt; memory -nomap; opt; write_json gowin_cascade.json"
module gowin_cascade(input wire clk, input wire rst);
    wire clk_osc, clk_fast, clk_divided;
    OSC #(.FREQ_DIV(10), .DEVICE("GW1NR-9C")) osc(.OSCOUT(clk_osc));
    rPLL #(.FCLKIN("25"), .IDIV_SEL(0), .FBDIV_SEL(3), .ODIV_SEL(8), .DYN_SDIV_SEL(100), .DYN_DA_EN("true"), .DEVICE("GW1NR-9C"))
        pll(.CLKIN(clk_osc), .CLKFB(1'b0), .RESET(1'b0), .RESET_P(1'b0), .FBDSEL(6'b0), .IDSEL(6'b0), .ODSEL(6'b0), .PSDA(4'b0), .DUTYDA(4'b0),
            .FDLY(4'b0), .CLKOUT(clk_fast), .CLKOUTD(clk_divided), .CLKOUTP(), .CLKOUTD3(), .LOCK());
    (* keep *) reg [31:0] fast = 0, divided = 0;
    always @(posedge clk_fast) fast <= fast + 1;
    always @(posedge clk_divided) divided <= divided + 1;
endmodule
