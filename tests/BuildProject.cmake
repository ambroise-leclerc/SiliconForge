# Makes the project directory of UI-Build (tests/ui/build.spec.js) and of UI-HdlEditor (tests/ui/hdl-editor.spec.js): an FPGA project for a Tang Nano 4K with its manifest,
# the blinking design of designs/blink already synthesized, and a command that only prints what a tool would. The
# command is one the command interpreter of Windows and `sh` both read. Run before each execution of the test (a
# fixture), since the test rewrites the manifest.
#   cmake -DSOURCE=<source directory> -DPROJECT=<directory> -P BuildProject.cmake
file(REMOVE_RECURSE ${PROJECT})
foreach(copied "designs/blink/blink.v;rtl/top.v" "designs/blink/blink.json;top.json" "designs/blink/tang-nano-4k.cst;tang-nano-4k.cst"
               "tests/data/fpga/usage/blink.json;usage.json"  # What Yosys says this design uses of a Gowin chip
               "tests/data/fpga/timing/blink-tang-nano-4k.json;timing.json")  # What nextpnr says of it once placed
    list(GET copied 0 from)
    list(GET copied 1 to)
    file(READ ${SOURCE}/${from} text)
    file(CONFIGURE OUTPUT ${PROJECT}/${to} CONTENT "${text}" @ONLY NEWLINE_STYLE UNIX)
endforeach()
# A VHDL source, for the editor (#380): the design is the Verilog one.
file(CONFIGURE OUTPUT ${PROJECT}/rtl/blink.vhd CONTENT [[-- A LED that blinks: the top bit of a counter of the clock.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity blink is
    port (clk : in std_logic; led : out std_logic);
end entity;

architecture rtl of blink is
    signal counter : unsigned(23 downto 0) := x"000000";
begin
    process (clk) begin
        if rising_edge(clk) then
            counter <= counter + 1;
        end if;
    end process;
    led <= counter(23);
end architecture;
]] @ONLY NEWLINE_STYLE UNIX)
file(CONFIGURE OUTPUT ${PROJECT}/siliconforge.json CONTENT [[{
  "formatVersion": 1,
  "environment": "fpga",
  "board": "tang-nano-4k",
  "sources": ["rtl/top.v"],
  "top": "blink",
  "build": ["echo rtl/top.v:9: Warning: the counter is wider than it needs"],
  "design": "top.json",
  "constraints": "tang-nano-4k.cst",
  "usage": "usage.json",
  "timing": "timing.json"
}
]] @ONLY NEWLINE_STYLE UNIX)
