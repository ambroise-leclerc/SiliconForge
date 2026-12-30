// Makes the netlists and the reference traces of this directory again: `node regenerate.js [name...]`, with yosys,
// iverilog and vvp on the PATH (OSS CAD Suite). See README.md.
//
// A netlist is what Yosys writes for <name>.v. A trace is what Icarus Verilog computes for the same source, driven by
// inputs drawn here: the engine replays the inputs on the netlist and must read the same outputs (#325).
const fs = require("fs");
const os = require("os");
const path = require("path");
const {execFileSync} = require("child_process");

const here = __dirname;
const word = "proc; opt; memory -nomap; opt";
// Each flow gives one netlist of the design; all of them replay the one trace of the source.
const designs = [
  {name: "blink", clock: "clk", steps: 60, bias: {button: 0.9}, flows: {"": word}},
  {name: "hierarchy", steps: 64, flows: {"": "proc; opt"}},
  {name: "comb_ops", steps: 200, flows: {"": word}},
  {name: "registers", clock: "clk", steps: 250, bias: {rst: 0.08, rst_n: 0.92, en: 0.6}, flows: {"": word}},
  {name: "wide", clock: "clk", steps: 50, flows: {"": word}},
  {name: "memories", clock: "clk", steps: 300, bias: {rst: 0.05, we: 0.5, we2: 0.3, re: 0.7}, flows: {"": word}},
  // The twin of vhdl_twin.vhd: its trace is also replayed by vhdl_twin.ghdl.json, the netlist GHDL makes of the VHDL.
  {name: "vhdl_twin", clock: "clk", steps: 400, bias: {reset: 0.04, we: 0.5}, flows: {"": word}},
  {name: "alu", clock: "clk", steps: 250, bias: {rst_n: 0.9, en: 0.8},
   flows: {"": word, ".gates": "synth -run :fine; opt; techmap; opt; abc -g all; opt_clean", ".lut": "synth -lut 4; opt_clean"}},
];

const run = (program, args, cwd) => execFileSync(program, args, {cwd, stdio: ["ignore", "pipe", "inherit"], encoding: "utf8"});

// A generator of its own: the traces do not depend on the version of a simulator, nor of node.
const random = (seed) => () => {
  seed ^= seed << 13; seed >>>= 0;
  seed ^= seed >>> 17;
  seed ^= seed << 5; seed >>>= 0;
  return seed / 4294967296;
};

for (const design of designs.filter((d) => process.argv.length < 3 || process.argv.slice(2).includes(d.name))) {
  for (const [suffix, flow] of Object.entries(design.flows)) {
    run("yosys", ["-q", "-p", `read_verilog ${design.name}.v; hierarchy -check -top ${design.name}; ${flow}; write_json ${design.name}${suffix}.json`], here);
    // A cell Yosys maps from its own library carries, in its `src`, the path of that library on the machine that ran
    // it: written "+/" here, as Yosys itself names its share directory, so that no netlist tells where it was made.
    const file = path.join(here, `${design.name}${suffix}.json`);
    const text = fs.readFileSync(file, "utf8");
    const portable = text.replace(/(?<=["|])[^"|]*?share[\\/]+yosys[\\/]+/g, "+/");
    if (portable !== text) fs.writeFileSync(file, portable);
  }
  const ports = Object.entries(JSON.parse(fs.readFileSync(path.join(here, `${design.name}.json`), "utf8")).modules[design.name].ports)
    .map(([name, port]) => ({name, width: port.bits.length, input: port.direction === "input"}));
  const inputs = ports.filter((port) => port.input && port.name !== design.clock);
  const outputs = ports.filter((port) => !port.input);
  const total = inputs.reduce((sum, port) => sum + port.width, 0);

  // The inputs of each step: mostly random, with now and then all zeros or all ones, where the corner cases are.
  const next = random(0x5f0e + design.name.length * 7919);
  const stimuli = [];
  for (let step = 0; step < design.steps; ++step)
    stimuli.push(inputs.map((port) => {
      const bias = design.bias?.[port.name];
      if (bias !== undefined) return next() < bias ? "1" : "0";
      const special = next();
      if (special < 0.06) return "0".repeat(port.width);
      if (special < 0.10) return "1".repeat(port.width);
      return Array.from({length: port.width}, () => (next() < 0.5 ? "1" : "0")).join("");
    }));

  const work = fs.mkdtempSync(path.join(os.tmpdir(), "sf-fpga-"));
  fs.writeFileSync(path.join(work, "stimuli.txt"), stimuli.map((values) => values.join("")).join("\n") + "\n");
  let offset = total;
  const connections = inputs.map((port) => { offset -= port.width; return `.${port.name}(v[${offset + port.width - 1}:${offset}])`; });
  if (design.clock) connections.push(`.${design.clock}(clk)`);
  outputs.forEach((port) => connections.push(`.${port.name}(${port.name})`));
  const show = `$display("%s ${outputs.map(() => "%b").join(" ")}", tag, ${outputs.map((port) => port.name).join(", ")});`;
  fs.writeFileSync(path.join(work, "tb.v"), `\`timescale 1ns/1ps
module tb;
  reg [${total - 1}:0] stimuli [0:${design.steps - 1}];
  reg [${total - 1}:0] v;
  reg clk = 0;
  reg [7:0] tag;
${outputs.map((port) => `  wire [${port.width - 1}:0] ${port.name};`).join("\n")}
  ${design.name} dut(${connections.join(", ")});
  integer i;
  initial begin
    $readmemb("stimuli.txt", stimuli);
    for (i = 0; i < ${design.steps}; i = i + 1) begin
      v = stimuli[i]; #1; tag = "A"; ${show}
${design.clock ? `      clk = 1; #1; tag = "R"; ${show}\n      clk = 0; #1; tag = "F"; ${show}` : ""}
    end
    $finish;
  end
endmodule
`);
  run("iverilog", ["-g2005", "-o", "tb.vvp", "tb.v", path.join(here, `${design.name}.v`)], work);
  const shown = run("vvp", ["-n", "tb.vvp"], work).split(/\r?\n/).filter((line) => /^[ARF] /.test(line));
  const perStep = design.clock ? 3 : 1;
  if (shown.length !== design.steps * perStep) throw new Error(`${design.name}: ${shown.length} lines of outputs for ${design.steps} steps`);
  // The format of a trace: tests/data/fpga/README.md.
  const lines = [`clock ${design.clock ?? "-"}`, `inputs ${inputs.map((port) => `${port.name}:${port.width}`).join(" ")}`,
                 `outputs ${outputs.map((port) => `${port.name}:${port.width}`).join(" ")}`];
  stimuli.forEach((values, step) => {
    lines.push(`> ${values.join(" ")}`);
    for (let index = 0; index < perStep; ++index) lines.push(shown[step * perStep + index]);
  });
  fs.writeFileSync(path.join(here, `${design.name}.trace`), lines.join("\n") + "\n");
  fs.rmSync(work, {recursive: true, force: true});
  console.log(`${design.name}: ${Object.keys(design.flows).length} netlist(s), ${design.steps} steps`);
}
