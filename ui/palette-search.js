// The search of the palette of the catalog (#125): a pure function over the catalog of siliconForge.catalog(), without the
// DOM and without a library. Insensitive to case and accents; every term of the query must match, as the beginning of a
// word or as letters of the name in order ("ptm" finds "Potentiometer"); the value of a resistor ("4k7"), a variant
// ("red") or an enum value fills the property of the result.
"use strict";

window.SiliconForgePaletteSearch = (() => {
  /** Lower case, without accents or the marks of the letters ("Résistance" -> "resistance", "µ" kept as "µ"). */
  const fold = (text) => String(text ?? "").normalize("NFD").replace(/\p{M}/gu, "").toLowerCase();
  const words = (text) => fold(text).split(/[^\p{L}\p{N}µΩ.]+/u).filter(Boolean);

  // The tiers, best first: a term matches the name, then a keyword, then the category, then a variant, then the description.
  // Letters of the name in order ("ptm") come after every exact way: they are the tolerant one.
  const tier = {nameWord: 0, keywordExact: 1, keywordWord: 2, variant: 3, category: 4, nameLetters: 5, description: 6};

  /** The indices of `name` that a term lights: the start of a word, else letters in order; null when it does not match. */
  const marksOf = (name, term) => {
    const folded = fold(name);
    for (let at = folded.indexOf(term); at !== -1; at = folded.indexOf(term, at + 1)) {
      if (at === 0 || !/[\p{L}\p{N}]/u.test(folded[at - 1])) return {kind: "word", marks: Array.from({length: term.length}, (_, i) => at + i)};
    }
    const marks = [];
    let from = 0;
    for (const letter of term) {
      const found = folded.indexOf(letter, from);
      if (found === -1) return null;
      marks.push(found);
      from = found + 1;
    }
    return {kind: "letters", marks};
  };

  /** The resistance in ohms that a term spells ("220", "4k7", "10k", "4.7k", "1M", "2.2 kΩ"), else null. */
  const resistanceOf = (term) => {
    const text = fold(term).replace(/\s+/g, "").replace(/ω|ohms?$/g, "").replace(",", ".");
    const unit = {"": 1, r: 1, k: 1e3, m: 1e6};
    let match = /^(\d+(?:\.\d+)?)([rkm])?$/.exec(text);
    let value;
    if (match) value = Number(match[1]) * unit[match[2] ?? ""];
    else if ((match = /^(\d+)([rkm])(\d+)$/.exec(text))) value = Number(`${match[1]}.${match[3]}`) * unit[match[2]];
    return Number.isFinite(value) && value > 0 ? value : null;
  };
  /** 4700 -> "4.7 kΩ". */
  const formatOhms = (value) => {
    const [scaled, prefix] = value >= 1e6 ? [value / 1e6, "M"] : value >= 1e3 ? [value / 1e3, "k"] : [value, ""];
    return `${Number(scaled.toPrecision(3))} ${prefix}Ω`;
  };
  const ordinal = (query) => fold(query).split(/\s+/).filter(Boolean);

  /**
   * Every type of `catalog` (`{categories, types}`) that matches `query`, best first. Each result is
   * `{type, name, label, properties, marks, tier, preset?}`: `properties` are those the term of a variant or a value sets,
   * `marks` the indices of the name to highlight. An empty query lists everything in the order of the catalog.
   * `recents` (types, the latest first) break the ties after the common types.
   */
  const search = (catalog, query, {recents = []} = {}) => {
    const terms = ordinal(query);
    const labelsOf = (path) => {
      const [top, sub] = String(path ?? "").split("/");
      const category = catalog.categories.find((item) => item.id === top);
      return [category?.label, category?.subcategories?.find((item) => item.id === sub)?.label].filter(Boolean);
    };
    const listed = catalog.types.map((entry, order) => ({entry, order}));
    if (!terms.length) return listed.map(({entry}) => ({type: entry.type, name: entry.name, label: entry.name, properties: {}, marks: [], tier: 0}));

    const results = [];
    for (const {entry, order} of listed) {
      const properties = {};
      const marks = new Set();
      let total = 0;
      let matched = true;
      let exactName = 0;
      let title = entry.name;
      for (const term of terms) {
        // The best way this term matches this type.
        let best = null;
        const consider = (value, extra = {}) => { if (best === null || value < best.value) best = {value, ...extra}; };
        const inName = marksOf(entry.name, term);
        if (inName) consider(inName.kind === "word" ? tier.nameWord : tier.nameLetters, {marks: inName.marks});
        if (fold(entry.name) === term) ++exactName;
        for (const keyword of entry.catalog?.keywords ?? []) {
          const folded = fold(keyword);
          if (folded === term) consider(tier.keywordExact);
          else if (words(keyword).some((word) => word.startsWith(term)) || folded.startsWith(term)) consider(tier.keywordWord);
        }
        if (labelsOf(entry.catalog?.category).some((label) => words(label).some((word) => word.startsWith(term)))) consider(tier.category);
        // A variant: the label of a preset, or a value of an enum property.
        for (const preset of entry.catalog?.presets ?? []) {
          if (words(preset.label).some((word) => word.startsWith(term)) && Object.keys(preset.properties ?? {}).length)
            consider(tier.variant, {properties: preset.properties, preset: preset.label});
        }
        for (const [name, schema] of Object.entries(entry.properties ?? {})) {
          const value = (schema.enum ?? []).find((item) => fold(item) === term || (term.length >= 3 && fold(item).startsWith(term)));
          if (value !== undefined) consider(tier.variant, {properties: {[name]: value}});
        }
        if (words(entry.description).some((word) => word.startsWith(term))) consider(tier.description);
        if (!best) { matched = false; break; }
        total += best.value;
        for (const index of best.marks ?? []) marks.add(index);
        Object.assign(properties, best.properties ?? {});
      }
      if (!matched) continue;
      if (Object.keys(properties).length) title = entry.name;
      results.push({type: entry.type, name: entry.name, label: title, properties, marks: [...marks].sort((a, b) => a - b), tier: total / terms.length,
                    exactName, common: Number.isInteger(entry.catalog?.common) ? entry.catalog.common : Infinity,
                    recent: recents.includes(entry.type) ? recents.indexOf(entry.type) : Infinity, order});
    }
    // A value ("4k7", "220") proposes a resistor of that value first, unless a type carries that word itself ("1602").
    if (terms.length === 1) {
      const ohms = resistanceOf(query);
      const resistor = catalog.types.find((entry) => entry.type === "resistor" && entry.properties?.resistance);
      const word = fold(query);
      const carried = catalog.types.some((entry) => entry.type !== "resistor"
        && ((entry.catalog?.keywords ?? []).some((keyword) => fold(keyword) === word) || words(entry.name).includes(word)));
      if (ohms !== null && resistor && !carried) {
        for (let at = results.length - 1; at >= 0; --at) if (results[at].type === "resistor") results.splice(at, 1);
        results.unshift({type: resistor.type, name: resistor.name, label: `${resistor.name} · ${formatOhms(ohms)}`, properties: {resistance: ohms}, marks: [],
                         tier: -1, exactName: 0, common: -1, recent: Infinity, order: -1, value: true});
      }
    }
    results.sort((a, b) => a.tier - b.tier || b.exactName - a.exactName || a.common - b.common || a.recent - b.recent || a.name.localeCompare(b.name));
    return results.map(({type, name, label, properties, marks, tier: score, value}) => ({type, name, label, properties, marks, tier: score, ...(value ? {value: true} : {})}));
  };

  /** The Levenshtein distance between two short strings. */
  const distance = (a, b) => {
    const row = Array.from({length: b.length + 1}, (_, i) => i);
    for (let i = 1; i <= a.length; ++i) {
      let diagonal = row[0];
      row[0] = i;
      for (let j = 1; j <= b.length; ++j) {
        const saved = row[j];
        row[j] = Math.min(row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] === b[j - 1] ? 0 : 1));
        diagonal = saved;
      }
    }
    return row[b.length];
  };
  /** The `count` types nearest to a query that matches nothing, by the name and the keywords. */
  const nearest = (catalog, query, count = 3) => {
    const wanted = fold(query).replace(/\s+/g, " ").trim();
    return catalog.types.map((entry) => ({entry, away: Math.min(...[entry.name, ...(entry.catalog?.keywords ?? [])].flatMap((text) => words(text).concat(fold(text)))
      .map((candidate) => distance(wanted, candidate)))}))
      .sort((a, b) => a.away - b.away || a.entry.name.localeCompare(b.entry.name)).slice(0, count).map(({entry}) => entry.type);
  };
  /** The categories with their number of results: `{id, label, depth, parent, count}`, in the order of the catalog. */
  const countByCategory = (catalog, results) => {
    const byType = new Map(catalog.types.map((entry) => [entry.type, entry.catalog?.category ?? ""]));
    const inCategory = (path, id) => path === id || path.startsWith(`${id}/`);
    const rows = [{id: "", label: "All", depth: 0, count: results.length}];
    for (const category of catalog.categories) {
      rows.push({id: category.id, label: category.label, depth: 0, count: results.filter((result) => inCategory(byType.get(result.type) ?? "", category.id)).length});
      for (const sub of category.subcategories ?? [])
        rows.push({id: `${category.id}/${sub.id}`, label: sub.label, depth: 1, count: results.filter((result) => inCategory(byType.get(result.type) ?? "", `${category.id}/${sub.id}`)).length});
    }
    return rows;
  };

  return {search, nearest, countByCategory, fold, resistanceOf, formatOhms};
})();
