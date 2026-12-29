# Makes the project directory of UI-Build (tests/ui/build.spec.js): an FPGA project for a Tang Nano 4K with its manifest,
# the blinking design of designs/blink already synthesized, and a command that only prints what a tool would. The
# command is one the command interpreter of Windows and `sh` both read. Run before each execution of the test (a
# fixture), since the test rewrites the manifest.
#   cmake -DSOURCE=<source directory> -DPROJECT=<directory> -P BuildProject.cmake
file(REMOVE_RECURSE ${PROJECT})
foreach(copied "designs/blink/blink.v;rtl/top.v" "designs/blink/blink.json;top.json" "designs/blink/tang-nano-4k.cst;tang-nano-4k.cst"
               "tests/data/fpga/usage/blink.json;usage.json")  # What Yosys says this design uses of a Gowin chip
    list(GET copied 0 from)
    list(GET copied 1 to)
    file(READ ${SOURCE}/${from} text)
    file(CONFIGURE OUTPUT ${PROJECT}/${to} CONTENT "${text}" @ONLY NEWLINE_STYLE UNIX)
endforeach()
file(CONFIGURE OUTPUT ${PROJECT}/siliconforge.json CONTENT [[{
  "formatVersion": 1,
  "environment": "fpga",
  "board": "tang-nano-4k",
  "sources": ["rtl/top.v"],
  "top": "blink",
  "build": ["echo rtl/top.v:9: Warning: the counter is wider than it needs"],
  "design": "top.json",
  "constraints": "tang-nano-4k.cst",
  "usage": "usage.json"
}
]] @ONLY NEWLINE_STYLE UNIX)
