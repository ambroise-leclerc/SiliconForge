// The architectures of the processors the page shows (#315, ADR 0015): what the CPU section and its Debug view know
// of a processor comes from the provider of its architecture (`state.arch`), not from the page. AVR is the first
// (ui/avr-disasm.js); a chip whose architecture has no provider shows its registers as the frame gives them, without
// flags, listing or call stack.
//
// A provider: {id, registers: {general(name), generalTitle, flags: {register, names}, summary},
//   unit, disassemble(bytes, address), isCall(line), stack: {pointer(registers, read), returnBytes(registers),
//   address(bytes), callBefore(back, wordAt)}}.
//
// - `registers.general(name)` says whether a register of the frame is one of the general registers, which have a
//   section of their own named `generalTitle`; the others are shown first. `flags` names the register of the flags
//   and its bits, the most significant first. `summary` names the registers the folded section sums up.
// - `disassemble(bytes, address)` gives the instructions of a piece of the program memory:
//   [{address, size (bytes), words, text, target}]. `unit` is the size, in bytes, an instruction is a multiple of.
// - `isCall(line)` says whether an instruction calls a function: Step over runs it to its return.
// - `stack.pointer(registers, read)` is the stack pointer, from the registers the description names
//   ([[name, address, value]]) or, without them, from the data memory (`read(address, count)` resolves with its bytes).
//   `stack.returnBytes(registers)` is the size of a return address on the stack and `stack.address(bytes)` the
//   address those bytes, as they are on the stack, give back to. `stack.callBefore(back, wordAt)`
//   resolves with the call the return address `back` follows ({from, target}, target null when it is not in the
//   instruction), or with null when no call ends there: `wordAt(address)` resolves with a word of the program.
"use strict";

window.SiliconForgeArchitectures = (() => {
  const entries = new Map();
  return {
    /** Adds the provider of an architecture and returns its id; an architecture has one provider. */
    register(entry) {
      if (typeof entry?.id !== "string" || !entry.id) throw new Error("An architecture needs an id");
      if (entries.has(entry.id)) throw new Error(`The architecture ${entry.id} already has a provider`);
      if (typeof entry.registers?.general !== "function") throw new Error(`The architecture ${entry.id} must say which registers are general`);
      entries.set(entry.id, Object.freeze({unit: 1, disassemble: null, isCall: () => false, stack: null, ...entry,
        registers: Object.freeze({generalTitle: "General registers", flags: null, summary: [], ...entry.registers})}));
      return entry.id;
    },
    /** The provider of an architecture, or null: the page then shows what every processor has. */
    get: (id) => entries.get(id) ?? null,
    has: (id) => entries.has(id),
    get ids() { return [...entries.keys()]; },
  };
})();
