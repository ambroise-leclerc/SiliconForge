Third-party files of the interface, copied unmodified (the source-map comment removed):

- `xterm/` — [xterm.js](https://github.com/xtermjs/xterm.js) 5.5.0 (`@xterm/xterm`) and its fit addon 0.10.0 (`@xterm/addon-fit`), MIT, see `xterm/LICENSE`.
- `webfront-pty/pty.mjs` — the xterm.js adapter of WebFront's PTY (`js/pty/index.mjs`, WebFront develop at e40133d), Apache-2.0 OR CECILL-B.
- `webfront-services/services.mjs` — the page side of WebFront's system services (`js/services/index.mjs`, WebFront 1.7.0), Apache-2.0 OR CECILL-B. Its C++ counterpart is `webfront::services::Window`, built in `apps/siliconforge/main.cpp`: update both together.
- `prism/` — [Prism](https://prismjs.com) 1.29.0 (core and the grammars of C, C++, Python, JSON, Bash, CMake, JavaScript, CSS, HTML/XML, Markdown, YAML, Makefile, TOML, INI, Rust, Verilog and VHDL, with `clike` and `markup` they extend), MIT, see `prism/LICENSE`. Loaded with `data-manual`: the editor calls `Prism.highlight` itself.
