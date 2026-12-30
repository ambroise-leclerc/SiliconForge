// A disassembler of the AVR instruction set, for the Debug view (ui/debug.js): the words of the program memory as the
// assembler writes them. It reads what the emulation holds and decides nothing of it: a word the emulated cores refuse
// is shown as a word (".dw"), whatever it is on other cores.
import {Architectures} from "./architectures.js";

export const Avr = (() => {
  const hex = (value, digits = 2) => `0x${value.toString(16).toUpperCase().padStart(digits, "0")}`;
  const r = (index) => `r${index}`;
  const setFlags = ["sec", "sez", "sen", "sev", "ses", "seh", "set", "sei"];
  const clearFlags = ["clc", "clz", "cln", "clv", "cls", "clh", "clt", "cli"];
  const branchSet = ["brcs", "breq", "brmi", "brvs", "brlt", "brhs", "brts", "brie"];
  const branchClear = ["brcc", "brne", "brpl", "brvc", "brge", "brhc", "brtc", "brid"];
  const signed = (value, bits) => (value & (1 << (bits - 1)) ? value - (1 << bits) : value);

  /**
   * One instruction: `word` at the byte address `at`, `next` the word after it (for the instructions of two words).
   * Gives {text, size (bytes), target (byte address a jump, a call or a branch goes to, or null)}.
   */
  const decode = (word, next, at) => {
    const d = (word >> 4) & 31, rr = (word & 15) | ((word >> 5) & 16);
    const d16 = 16 + ((word >> 4) & 15), k8 = ((word >> 4) & 0xF0) | (word & 15);
    const one = (text, target = null) => ({text, size: 2, target});
    const two = (text, target = null) => ({text, size: 4, target});
    const pair = (name, same) => one(d === rr && same ? `${same} ${r(d)}` : `${name} ${r(d)}, ${r(rr)}`);
    const top = word >> 12;
    if (word === 0x0000) return one("nop");
    if ((word & 0xFF00) === 0x0100) return one(`movw ${r(((word >> 4) & 15) * 2)}, ${r((word & 15) * 2)}`);
    if ((word & 0xFF00) === 0x0200) return one(`muls ${r(d16)}, ${r(16 + (word & 15))}`);
    if ((word & 0xFF00) === 0x0300) {
      const name = ["mulsu", "fmul", "fmuls", "fmulsu"][((word >> 6) & 2) | ((word >> 3) & 1)];
      return one(`${name} ${r(16 + ((word >> 4) & 7))}, ${r(16 + (word & 7))}`);
    }
    switch (word & 0xFC00) {
      case 0x0400: return pair("cpc");
      case 0x0800: return pair("sbc");
      case 0x0C00: return pair("add", "lsl");
      case 0x1000: return pair("cpse");
      case 0x1400: return pair("cp");
      case 0x1800: return pair("sub");
      case 0x1C00: return pair("adc", "rol");
      case 0x2000: return pair("and", "tst");
      case 0x2400: return pair("eor", "clr");
      case 0x2800: return pair("or");
      case 0x2C00: return pair("mov");
      case 0x9C00: return pair("mul");
      default: break;
    }
    const immediate = {3: "cpi", 4: "sbci", 5: "subi", 6: "ori", 7: "andi", 14: "ldi"}[top];
    if (immediate) return one(`${immediate} ${r(d16)}, ${hex(k8)}`);
    if ((word & 0xD000) === 0x8000) {  // ldd, std: a displacement from Y or Z
      const q = ((word >> 8) & 0x20) | ((word >> 7) & 0x18) | (word & 7);
      const base = word & 8 ? "Y" : "Z", place = q ? `${base}+${q}` : base;
      return one(word & 0x200 ? `${q ? "std" : "st"} ${place}, ${r(d)}` : `${q ? "ldd" : "ld"} ${r(d)}, ${place}`);
    }
    if ((word & 0xFE00) === 0x9000) {
      const low = word & 15;
      if (low === 0) return two(`lds ${r(d)}, ${hex(next, 4)}`);
      const from = {1: "Z+", 2: "-Z", 9: "Y+", 10: "-Y", 12: "X", 13: "X+", 14: "-X"}[low];
      if (from) return one(`ld ${r(d)}, ${from}`);
      if (low === 4 || low === 5) return one(`lpm ${r(d)}, ${low === 4 ? "Z" : "Z+"}`);
      if (low === 6 || low === 7) return one(`elpm ${r(d)}, ${low === 6 ? "Z" : "Z+"}`);
      if (low === 15) return one(`pop ${r(d)}`);
    }
    if ((word & 0xFE00) === 0x9200) {
      const low = word & 15;
      if (low === 0) return two(`sts ${hex(next, 4)}, ${r(d)}`);
      const to = {1: "Z+", 2: "-Z", 9: "Y+", 10: "-Y", 12: "X", 13: "X+", 14: "-X"}[low];
      if (to) return one(`st ${to}, ${r(d)}`);
      if (low === 15) return one(`push ${r(d)}`);
    }
    if ((word & 0xFE00) === 0x9400) {
      const low = word & 15;
      const unary = {0: "com", 1: "neg", 2: "swap", 3: "inc", 5: "asr", 6: "lsr", 7: "ror", 10: "dec"}[low];
      if (unary) return one(`${unary} ${r(d)}`);
      if ((word & 0xFF8F) === 0x9408) return one(setFlags[(word >> 4) & 7]);
      if ((word & 0xFF8F) === 0x9488) return one(clearFlags[(word >> 4) & 7]);
      const implied = {0x9409: "ijmp", 0x9419: "eijmp", 0x9509: "icall", 0x9519: "eicall", 0x9508: "ret", 0x9518: "reti", 0x9588: "sleep",
                       0x9598: "break", 0x95A8: "wdr", 0x95C8: "lpm", 0x95D8: "elpm", 0x95E8: "spm"}[word];
      if (implied) return one(implied);
      if ((word & 0x0E) === 0x0C || (word & 0x0E) === 0x0E) {  // jmp, call: 22 bits, in words
        const target = ((((word >> 3) & 0x3E) | (word & 1)) * 0x10000 + next) * 2;
        return two(`${word & 2 ? "call" : "jmp"} ${hex(target, 4)}`, target);
      }
    }
    if ((word & 0xFE00) === 0x9600) {
      const k6 = ((word >> 2) & 0x30) | (word & 15);
      return one(`${word & 0x100 ? "sbiw" : "adiw"} ${r(24 + ((word >> 4) & 3) * 2)}, ${hex(k6)}`);
    }
    if ((word & 0xFC00) === 0x9800) {
      const name = ["cbi", "sbic", "sbi", "sbis"][(word >> 8) & 3];
      return one(`${name} ${hex((word >> 3) & 31)}, ${word & 7}`);
    }
    if (top === 11) {
      const port = hex(((word >> 5) & 0x30) | (word & 15));
      return one(word & 0x800 ? `out ${port}, ${r(d)}` : `in ${r(d)}, ${port}`);
    }
    if (top === 12 || top === 13) {
      const target = at + 2 + signed(word & 0xFFF, 12) * 2;
      return one(`${top === 12 ? "rjmp" : "rcall"} ${hex(target & 0xFFFFFF, 4)}`, target);
    }
    if ((word & 0xF800) === 0xF000) {
      const target = at + 2 + signed((word >> 3) & 0x7F, 7) * 2;
      return one(`${(word & 0x400 ? branchClear : branchSet)[word & 7]} ${hex(target & 0xFFFFFF, 4)}`, target);
    }
    if ((word & 0xF808) === 0xF800) {
      const name = ["bld", "bst", "sbrc", "sbrs"][(word >> 9) & 3];
      return one(`${name} ${r(d)}, ${word & 7}`);
    }
    return one(`.dw ${hex(word, 4)}`);
  };

  /**
   * The instructions in `bytes` (program memory, little-endian words), the first at the byte address `start`:
   * [{address, size, words: [..], text, target}], until `bytes` ends. An instruction of two words cut by the end is left out.
   */
  const disassemble = (bytes, start) => {
    const lines = [];
    const wordAt = (offset) => (offset + 1 < bytes.length ? bytes[offset] | (bytes[offset + 1] << 8) : null);
    for (let offset = 0; offset + 1 < bytes.length;) {
      const word = wordAt(offset), next = wordAt(offset + 2);
      const instruction = decode(word, next ?? 0, start + offset);
      if (instruction.size === 4 && next === null) break;
      lines.push({address: start + offset, size: instruction.size, words: instruction.size === 4 ? [word, next] : [word], text: instruction.text, target: instruction.target});
      offset += instruction.size;
    }
    return lines;
  };

  // What the CPU section and the Debug view know of an AVR (ui/architectures.js).
  Architectures?.register({
    id: "avr",
    registers: {
      general: (name) => /^R\d+$/.test(name), generalTitle: "r0 to r31",
      flags: {register: "SREG", names: [..."ITHSVNZC"]}, summary: ["PC", "SREG"],
    },
    unit: 2,
    disassemble,
    isCall: (line) => /^(call|rcall|icall|eicall)\b/.test(line?.text ?? ""),
    stack: {
      // The registers the description names, else where every classic AVR has it.
      async pointer(registers, read) {
        const value = (name) => registers.find(([other]) => other === name)?.[2];
        let low = value("SPL"), high = value("SPH") ?? 0;
        if (low === undefined) [low, high] = await read(0x5D, 2);
        return (high << 8) | low;
      },
      // Three bytes beyond 128 KiB of program.
      returnBytes: (registers) => (registers.some(([name]) => name === "EIND") ? 3 : 2),
      // A return address is pushed low byte first on a stack that grows down: its high byte is the first met. It
      // counts words.
      address: (bytes) => bytes.reduce((sum, byte) => sum * 256 + byte, 0) * 2,
      // What may have pushed it: a call of two words, a relative call, or a call through Z, whose target is not in
      // the instruction.
      async callBefore(back, wordAt) {
        const first = await wordAt(back - 4), second = await wordAt(back - 2);
        if (second === null) return null;
        if (first !== null && (first & 0xFE0E) === 0x940E) return {from: back - 4, target: ((((first >> 3) & 0x3E) | (first & 1)) * 0x10000 + second) * 2};
        if ((second & 0xF000) === 0xD000) return {from: back - 2, target: back + ((second & 0xFFF) - (second & 0x800 ? 0x1000 : 0)) * 2};
        if (second === 0x9509 || second === 0x9519) return {from: back - 2, target: null};
        return null;
      },
    },
  });

  return {decode, disassemble, hex};
})();
