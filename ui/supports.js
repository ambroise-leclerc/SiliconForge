// The supports a circuit can have (#129, ADR 0013): a format of breadboard, or a board that carries the chip. What the
// New card, the inspector of the chip and the palette share: names, thumbnails and the operations that change one for another.
window.SiliconForge = window.SiliconForge || {};
window.SiliconForge.supports = (() => {
  const formats = [["full", "Breadboard"], ["half", "Half breadboard, 30 columns"], ["mini", "Mini breadboard, 17 columns, no rails"]];
  /** The value that names the support of `circuit`: "full", "half", "mini" or "board:<id>". */
  const of = (circuit) => (circuit.chip.board ? `board:${circuit.chip.board}` : (circuit.board?.layout ?? "full"));
  const label = (board) => (board.mount === "standalone" ? `${board.name}, with a half breadboard beside it` : `${board.name}, adapter`);

  /** A small drawing of a support: a breadboard with or without rails, or a board with its two rows of points. */
  const thumbnail = (value, board = null) => {
    const ns = "http://www.w3.org/2000/svg";
    const svg = document.createElementNS(ns, "svg");
    svg.setAttribute("viewBox", "0 0 64 32");
    svg.setAttribute("class", "sf-support-thumb");
    svg.setAttribute("aria-hidden", "true");
    const rect = (x, y, width, height, name) => {
      const element = document.createElementNS(ns, "rect");
      for (const [key, number] of Object.entries({x, y, width, height, rx: 1.5})) element.setAttribute(key, number);
      element.setAttribute("class", name);
      svg.append(element);
    };
    if (value.startsWith("board:")) {
      const standalone = board?.mount === "standalone";
      const width = standalone ? 44 : 28, left = (64 - width) / 2;
      rect(left, 4, width, 24, "sf-thumb-board");
      for (let x = left + 3; x < left + width - 3; x += 5) { rect(x, 7, 2, 2, "sf-thumb-hole"); rect(x, 23, 2, 2, "sf-thumb-hole"); }
      rect(26, 12, 12, 8, "sf-thumb-chip");
    } else {
      const width = value === "mini" ? 28 : value === "half" ? 44 : 60, left = (64 - width) / 2;
      rect(left, 2, width, 28, "sf-thumb-plate");
      if (value !== "mini") { rect(left + 2, 4, width - 4, 1.5, "sf-thumb-rail"); rect(left + 2, 26.5, width - 4, 1.5, "sf-thumb-rail"); }
      for (let x = left + 3; x < left + width - 3; x += 4) for (const y of [9, 12, 19, 22]) rect(x, y, 1.5, 1.5, "sf-thumb-hole");
    }
    return svg;
  };

  /** The wires that go to a point of the standalone board of `circuit`, which `choice` would take away. */
  const stranded = (circuit, choice) => {
    if (circuit.chipBoard?.mount !== "standalone" || choice === of(circuit)) return [];
    return (circuit.wires ?? []).filter((wire) => [wire.from, wire.to].some((end) => end.startsWith("@"))).map((wire) => wire.id);
  };

  /** Where a board dragged from the palette is dropped on the view of the breadboard, from the point of the world under
      the pointer: the place of a board of its own, centred on it (`at`, in hole pitches), or the column of an adapter. */
  const placeOf = (carrier, point, view) => {
    const x = (point.x - view.hole("j1").x) / view.pitch + 1;
    const y = (point.y - view.hole("T-1").y) / view.pitch;
    const [width = 1, height = 1] = carrier.size ?? [];
    if (carrier.mount === "standalone") return {at: [Math.round(x - width / 2), Math.round(y - height / 2)]};
    return {column: Math.max(1, Math.round(x - (width - 1) / 2))};
  };

  /** The operations of `circuit::apply` that give `circuit` the support `choice`. `half` is half the legs of the chip.
      `place` ({at} or {column}, see placeOf) says where the board was dropped; without it, the usual place. */
  const operations = (circuit, half, choice, boards, place = null) => {
    const standalone = circuit.chipBoard?.mount === "standalone";
    const columns = circuit.board?.columns ?? 30;
    // A board of its own can be alone: a half breadboard comes first for anything that is plugged.
    const breadboard = circuit.board ? [] : [{op: "setBoard", board: {columns: 30, layout: "half"}}];
    if (choice.startsWith("board:")) {
      const id = choice.slice(6), board = boards.find((candidate) => candidate.id === id);
      if (board?.mount === "standalone") return [{op: "setChip", board: id, at: place?.at ?? [circuit.board ? columns + 3 : 0, 0]}];
      // The chip slides back when the adapter is wider than what is left of the board from its column.
      const column = Math.max(1, Math.min(place?.column ?? circuit.chip.column ?? 1, columns - (board?.size?.[0] ?? 1) + 1));
      return [...breadboard, {op: "setChip", column, board: id}];
    }
    const length = choice === "half" ? 30 : choice === "mini" ? 17 : columns;
    // The chip slides back when the board becomes too short for it (its legs go to the last columns at most).
    const column = Math.max(1, Math.min(circuit.chip.column ?? 1, length - half + 1));
    // The rails of a full breadboard, and their cut, stay as they were: only the format and the length are changed here.
    const kept = choice === "full" ? Object.fromEntries(["rails", "railSplit"].filter((key) => key in (circuit.board ?? {})).map((key) => [key, circuit.board[key]])) : {};
    const chip = circuit.chip.board ? [{op: "setChip", column, board: null}]
      : !standalone && column !== circuit.chip.column ? [{op: "setChip", column}] : [];
    return [...chip, {op: "setBoard", board: {columns: length, layout: choice, ...kept}}];
  };

  return {formats, of, label, thumbnail, stranded, placeOf, operations};
})();
