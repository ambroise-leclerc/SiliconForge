// The clocks a design makes inside a GW1NSR-4C (#344): its oscillator, and a PLL with its four outputs, a counter on
// each. The primitives are declared from the cells of Yosys and stay black boxes in the netlist: SiliconForge runs its
// own model of them (include/siliconforge/arch/fpga/Clocks.hpp).
//   yosys -q -p "read_verilog -lib +/gowin/cells_sim.v +/gowin/cells_xtra_gw1n.v; read_verilog gowin_clocks.v; hierarchy -check -top gowin_clocks -purge_lib; proc; opt; memory -nomap; opt; write_json gowin_clocks.json"
module gowin_clocks(input wire clk, input wire rst);
    wire clk_osc, clk_fast, clk_late, clk_eighth, clk_third, lock;
    OSCZ #(.FREQ_DIV(10)) osc(.OSCEN(1'b1), .OSCOUT(clk_osc));
    PLLVR #(.FCLKIN("27"), .IDIV_SEL(3), .FBDIV_SEL(10), .ODIV_SEL(16), .PSDA_SEL("0100"), .DUTYDA_SEL("1000"),
            .DYN_IDIV_SEL("false"), .DYN_FBDIV_SEL("false"), .DYN_ODIV_SEL("false"), .CLKFB_SEL("internal"), .DYN_SDIV_SEL(8), .DEVICE("GW1NSR-4C"))
        pll(.CLKIN(clk), .CLKFB(1'b0), .RESET(rst), .RESET_P(1'b0), .VREN(1'b1), .FBDSEL(6'b0), .IDSEL(6'b0), .ODSEL(6'b0), .PSDA(4'b0),
            .DUTYDA(4'b0), .FDLY(4'b0), .CLKOUT(clk_fast), .CLKOUTP(clk_late), .CLKOUTD(clk_eighth), .CLKOUTD3(clk_third), .LOCK(lock));
    (* keep *) reg [31:0] inner = 0, fast = 0, late = 0, eighth = 0, third = 0;
    (* keep *) reg [15:0] slow = 0, crossed = 0;
    (* keep *) wire locked = lock;
    always @(posedge clk_osc) inner <= inner + 1;
    always @(posedge clk_fast) fast <= fast + 1;
    always @(posedge clk_late) late <= late + 1;
    always @(posedge clk_eighth) eighth <= eighth + 1;
    always @(posedge clk_third) third <= third + 1;
    always @(posedge clk) slow <= slow + 1;
    always @(posedge clk_fast) crossed <= slow;
endmodule
