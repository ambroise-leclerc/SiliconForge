// The clocks of a Gowin chip, on a Sipeed Tang Nano 4K: two LEDs blink once a second, each by a clock made inside the
// chip. The LED of the board counts the crystal through a PLL, so it is exact. The other one counts the oscillator of
// the chip, which its vendor only holds to within 5 %: on a real board they drift apart, here they run at their nominal
// frequencies. The key held down resets the PLL: the LED of the board stops where it is until the PLL has locked again.
module clocks(
    input  wire clk,      // 27 MHz, the crystal of the board
    input  wire key,      // Low while held
    output wire led,      // On the PLL
    output wire osc_led   // On the oscillator
);
    // 27 MHz / 9 = 3 MHz at the phase detector, x 8 = 24 MHz, with the VCO at 24 x 32 = 768 MHz; then / 128 = 187.5 kHz.
    wire clk_pll, locked;
    PLLVR #(
        .FCLKIN("27"), .DEVICE("GW1NSR-4C"), .IDIV_SEL(8), .FBDIV_SEL(7), .ODIV_SEL(32), .DYN_SDIV_SEL(128),
        .DYN_IDIV_SEL("false"), .DYN_FBDIV_SEL("false"), .DYN_ODIV_SEL("false"), .CLKFB_SEL("internal")
    ) pll (
        .CLKIN(clk), .CLKFB(1'b0), .RESET(~key), .RESET_P(1'b0), .VREN(1'b1), .CLKOUTD(clk_pll), .LOCK(locked),
        .FBDSEL(6'b0), .IDSEL(6'b0), .ODSEL(6'b0), .PSDA(4'b0), .DUTYDA(4'b0), .FDLY(4'b0),
        .CLKOUT(), .CLKOUTP(), .CLKOUTD3()
    );
    reg [16:0] pll_count = 17'd0;
    reg        pll_led   = 1'b0;
    always @(posedge clk_pll)
        if (pll_count == 17'd93749) begin  // Half a second
            pll_count <= 17'd0;
            pll_led   <= ~pll_led;
        end else
            pll_count <= pll_count + 17'd1;

    // 250 MHz / 128 = 1.953125 MHz.
    wire clk_osc;
    OSCZ #(.FREQ_DIV(128)) osc(.OSCEN(1'b1), .OSCOUT(clk_osc));
    reg [19:0] osc_count = 20'd0;
    reg        osc_state = 1'b0;
    always @(posedge clk_osc)
        if (osc_count == 20'd976562) begin  // Half a second, to half a period
            osc_count <= 20'd0;
            osc_state <= ~osc_state;
        end else
            osc_count <= osc_count + 20'd1;

    assign led     = pll_led;
    assign osc_led = osc_state;
endmodule
