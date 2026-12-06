# UI tests

`board.spec.js` is a [Jasmine](https://jasmine.github.io/) suite that runs **inside** the SiliconForge page, against a
live emulated MCU. It drives the firmware through `window.siliconForge`, the automation API exposed by
[`ui/siliconforge.js`](../../ui/siliconforge.js):

| Call | Effect |
| --- | --- |
| `run()`, `pause()`, `step()`, `reset()`, `setSpeed(factor)` | Simulation controls (`0` = as fast as possible) |
| `send(text)` | Bytes received by USART0 |
| `setPin(name, 1 \| 0 \| null)`, `setVoltage(name, volts)` | Drive or release an input (a probe on its net), apply an analog voltage (turns the potentiometer that feeds the pin, if any) |
| `circuit()`, `circuits()`, `selectCircuit(name)`, `loadCircuit(name, text)` | The circuit the chip is plugged in, the built-in ones, and changing it |
| `moveComponent(id, holes)` | Moves terminals of a component or of a wire (`"wire-3"`) to other holes: `moveComponent("r-d13", {b: "h20"})`, within the limits of its footprint |
| `circuitEditor.edit(operation)` | Applies an edit operation of `circuit::apply` (`add`, `remove`, `move`, `setProperty`, `setView`, `rename`, `addWire`, `setChip`, `setName`, `batch`; see `schemas/circuit-operation.schema.json`) and resolves to `{revision, created}`; rejects with `siliconforge.invalidEdit` (`"<JSON pointer>: <rule>"`) or `siliconforge.unknownComponent`. The emulation keeps running |
| `circuitEditor.amend(operation, revision)` | Like `edit`, but joins the edit that returned `revision` in the undo history (one undo takes both back) while the circuit is still at that revision; otherwise an edit of its own. The inspector sends each change of a burst on one field this way (#122) |
| `circuitEditor.undo()`, `circuitEditor.redo()` | Undo and redo the edits of the session (200 kept, shared with the agent and every page), resolve to `{revision}`; nothing happens on an empty history |
| `circuitEditor.revision` | The latest circuit revision the bridge returned or pushed: what the board is catching up with |
| `circuitEditor.canUndo`, `circuitEditor.canRedo` | Whether there is something to undo or redo, from the last frame |
| `circuitEditor.selection`, `circuitEditor.select(ids)`, `circuitEditor.remove(ids)` | The ids of the parts selected on the breadboard (`":chip"` for the chip, which no part id can be); `select` takes an id, an array or `[]` and returns the selection (unknown ids are left out); `remove` deletes parts (the selection when no id is given) as one edit that can be undone |
| `circuitEditor.duplicate()`, `circuitEditor.rotate()` | Duplicates the selection to the first free place on its right, then below (the copy becomes the selection); turns the selection, or the armed ghost, a quarter turn clockwise |
| `circuitEditor.clipboard` | The fragment copied in the page (`Ctrl+C`): `{siliconforge: "circuit-fragment", components, wires}`, null before |
| `circuitEditor.arm(fragment, {sticky, footprints})`, `disarm()`, `armed` | Arms a fragment as a ghost under the pointer, placed by a click (Shift+click keeps it armed when `sticky`); `footprints` gives those of types the circuit does not use yet |
| `circuitEditor.settled()` | Resolves once the board shows the circuit of the last frame: an edit is drawn asynchronously |
| `circuitEditor.dock` | The dock of the common parts (ui/catalog.js): `tiles` (types of the tiles, common then recent), `recents`, `armed` (the type armed from it, or null), `arm(type, properties)`, `element`, `ready` (resolves once the catalog is loaded) |
| `circuitEditor.dragging` | Whether a part is dragged on the board, a dipole stretched, or a ghost carried over it |
| `circuitEditor.tool`, `circuitEditor.setTool(name)` | The active tool of the breadboard, `"select"` (the default) or `"wire"`; `setTool` chooses it as `V` and `W` do (and drops a wire being drawn), returns it, and throws for another name |
| `circuitEditor.net(hole)` | The net of a hole (`"j24"`, `"T-5"`) as the page computes it from the circuit drawn: `{holes, label}`, every hole joined to it by its strip and the wires, and what it carries (the chip pin `"D13"`, else `"5 V"` or `"GND"` for a rail, else `null`); `null` for a string that is not a hole of the board (beyond its columns, in a gap of a rail) |
| `circuitEditor.inspector` | The inspector of the selection (#122, `ui/inspector.js`): `visible`, `element` (the `<form>` card), `fields` (the names of the fields shown, in order), `field(name)` (the row of a field, `.ins-field`, with its `<label>`, control, `.ins-error` and `.ins-reset`), `thumbnail` (the `<svg>` of the part, null for the chip or several parts), `focus()` (the first field, as `Enter` does), `settle()` (closes the burst of changes now, as 500 ms of quiet or a blur do), and the value helpers `parse(text, unit)` (`"4k7"` -> 4700, NaN when refused), `format(value)` (4700 -> `"4.7 k"`) and `neighbour(value, direction, 12 \| 24)` (the next value of the E12 or E24 series) |
| `circuitEditor.palette` | The palette of the whole catalog (#125, `ui/palette.js`): `open()`, `close()`, `search(text)` (the results `[{type, name, label, properties, marks}]`), `choose(type, properties)` (arms the part, as Enter does), `isOpen`, `rows` (the types listed), `active`, `useCatalog(catalog)`. `SiliconForgePaletteSearch.search(catalog, query)` is the pure search; `catalog()` also gives each type its `state` and `usedIn` |
| `circuitEditor.camera` | The camera of the board (#127, `ui/camera.js`): `state` (`{x, y, scale}`, the transform of the root group `board.world`), `percent`, `set(state, {animate})`, `zoomAtScreen(clientX, clientY, factor)`, `stepIn()`, `stepOut()`, `fit()`, `fitSelection()`, `reset()`, `panBy(dx, dy)`. Hole positions on the screen go through `world.getScreenCTM()`, which includes it; `SiliconForgeCamera.math` has the pure functions |
| `circuitEditor.diagnostics` | The issues of the circuit (#128, `ui/diagnostics.js`): `diagnostics` (the list shown, `{rule, severity, components, holes, message, fix}`), `badges`, `bubble` (the open bubble or null), `counter`, `previewing` (a correction shown as a ghost), `open(i)`, `next()` (as F8), `goTo(i)`. The state carries `diagnostics` and `diagnosticsRevision`; `view.ignored` of a component lists the rules it ignores |
| `circuitEditor.shortcuts` | The list of the shortcuts opened by `?` (#135, `ui/shortcuts.js`): `open()`, `close()`, `isOpen`, `groups` (`[{title, rows: [{keys, what}]}]`), `element` |
| `circuitEditor.files` | New, save and drafts (#126, `ui/circuit-files.js`): `create({name, mcu, columns})` (as **Create**), `openNew()`, `card` (the card open under the top bar, a `<form role=dialog>`, or null), `save()` (as `Ctrl+S`: the file of the circuit, else the card that names it; a download in a session of the service), `saveAs()`, `download()` and `lastDownload` (`{name, text}`, as **Export**), `conflict` (`{path, exists}` while **Keep mine** / **Use disk** is asked), `keepMine()`, `useDisk()`, `list` (`{builtin, project, drafts}`) and `refreshList()`, `starters` (the ids of the starter cards shown), `startersElement`, `start(id)` (as a click on a card), `toast` (the message that offers to restore a draft), `fileName(name)` (`"Night light"` -> `"night-light"`). The C++ side: `sf.circuit.create`, `text`, `list`, `restore`, `starters`, `start`, and on the workstation `open` and `save` (see [CIRCUIT-EDITOR.md](../../docs/CIRCUIT-EDITOR.md#partir-de-zéro-enregistrer-ne-rien-perdre)) |
| `component(id)`, `setComponent(id, name, value)` | State of a component in the last frame (`{brightness}`, `{pressed}`...), and the user's interactions (`"pressed"`, 1) |
| `examples()`, `loadExample(id)` | Built-in firmware with their circuits |
| `catalog()` | The component catalog of the editor (#123), fetched once: `{categories, types}`, each type with its `catalog` entry (category, keywords, common rank, reference placement, presets), terminals, properties and footprint; see [CIRCUITS.md](../../docs/CIRCUITS.md#catalogue). `SiliconForge.components.preview(type, properties, options)` resolves to a standalone `<svg>` of the type drawn on its reference placement (`options.state`, `options.holes`), or to a fallback with `data-fallback` |
| `instruments` | The capture and its measurements: `sync()`, `samples(pin)`, `measure(pin, from, to)`, `decodeUart(pin)`, `vcd()`; see [the guide](../../docs/INSTRUMENTS.md) |
| `devices` | The bench devices of the bottom panel: `show([...])`, `visible`, `faceplate(id)`; see [the instruments guide](../../docs/INSTRUMENTS.md#les-appareils-du-banc) |
| `terminal` | The agent terminal (#55): `clients`, `open(id)`, `hangUp()`, `state`, the xterm.js `terminal`; see [the terminal guide](../../docs/TERMINAL.md) |
| `editor` | The editor of the project sources (#56): `files`, `open(path)`, `text`, `save()`, `state`, `conflict`, `keepMine()`, `useDisk()`, `restore()`, `view(mode)`, `poll()`; see [the editor guide](../../docs/EDITOR.md) |
| `bench` | The bench (#60): `list()`, `run(scenarioFile)`, `open(runName)`, the shown `result`, `differences(a, b)`; see [the bench guide](../../docs/BANC.md) |
| `side` | The tabs of the side column (#75): `select("bench" \| "terminal" \| "editor")`, `selected` |
| `agent` | The calls of the agent's MCP tools (#76): `entries`, `enabled`, `drives`, `setDrives(bool)`, `unseen`; see [the agent guide](../../docs/AGENT-MCP.md) |
| `load(name, Uint8Array)` | Load an Intel HEX or ELF firmware |
| `state`, `output`, `pin(name)` | Last frame pushed by the emulator, serial output since reset |
| `waitFor(predicate, ms)`, `waitForSerial(text, ms)`, `waitForPin(name, level, ms)` | Promises resolved on the frame that satisfies them |

Pins are named after the datasheet (`PB5`) or the Arduino Uno board (`D13`).

## Running the suite

On macOS (WKWebView) and Windows (WebView2), only `UI-Terminal`, `UI-TerminalClients` and `UI-Editor` run (#55, #56); they need the desktop session of a logged-in user. `UI-Terminal` and `UI-Editor` adapt their few shell commands to `cmd.exe`.

On Linux, install `libwebkitgtk-6.0-dev`, `xvfb` and `xauth` before configuring. Build with the application and tests
enabled, then run:

```sh
cmake --build build
ctest --test-dir build -L ui --output-on-failure
```

`UI-CircuitEditorView`, `UI-CircuitEditorMcuBoard` and `UI-CircuitEditorLoad` require the work of an image to take at most
16 ms, 9 times in 10. The interval between images, painting included (at most 17 ms), is only reported there: it depends on
the machine, is not held on the Linux CI runner, and is required on a machine with a GPU, from its desktop session, with
`tests/ui/measure-frame-period.sh [build directory]` (Linux; keep the windows visible; see « Coût d’une image » in
[CIRCUIT-EDITOR.md](../../docs/CIRCUIT-EDITOR.md)).

WebFront runs the specs in native WebKitGTK windows under Xvfb, against the firmware built from `firmware/src` (`firmware/prebuilt` without avr-gcc):

| Test | Spec | Firmware | Checks |
| --- | --- | --- | --- |
| `UI-CircuitEditorJourney` | `circuit-editor-journey.spec.js` | `blink.hex`, `blink_mega.hex` | The journey of the recipe (#135) by gestures, with the pointer, with the keyboard alone and on the ATmega2560 board: build, 470, 1 Hz in simulated time, undo and redo, save and reload; one gesture to a blinking LED from the starter, 8 by hand; names, `tabindex` and the contrast of the tokens in both themes. Project directory remade by `UI-CircuitEditorJourney-Project` |
| `UI-CircuitEditorShortcuts` | `circuit-editor-shortcuts.spec.js` | `blink.hex` | Every row of the list opened by `?` is pressed and its effect checked |
| `UI-CircuitEditorLoad` | `circuit-editor-load.spec.js` | `blink.hex` | 200 parts and 300 wires: opening, drag of 20 parts, undo (see CIRCUIT-EDITOR.md, "Performance") |
| `UI-EditorTour` | `editor-tour.spec.js` | `blink.hex` | The animation of the editor for the README (`captures/editor/`) and the pictures of its guide (`captures/guide-*.png`) |
| `UI-Uart` | `board.spec.js` | `uart_echo.hex` | Serial console and controls |
| `UI-Blink` | `blink.spec.js` | `blink.hex` | D13 toggles and the pin view follows |
| `UI-Led` | `led.spec.js` | `blink.hex` | Breadboard LED `.bb-led[data-pin="D13"]`, on the simulated clock. At ×5 (a frame covers ~0.17 s, under a half-period) the frame's `data-level`, the high fraction, places each edge: every half-period is 0.5 s ± 1 %. At full speed a frame holds several edges, so the pin's `edges` counts are summed over the longest run of consecutive frames (`state.frame`): the count fixes the half-period to one edge (~2 % over 24 s) and the LED level of every frame must match the blink computed in closed form. Frames skipped by a slow client are excluded
| `UI-Bench` | `bench.spec.js` | none | A scenario of a project directory (made in the build tree) runs from the window with the engine of `siliconforge bench`; verdict, measurements, steps and trace are shown; a second run reproduces the first byte for byte; the evidence of a failed run is found again by `open`; names with a path are refused with a typed error |
| `UI-Agent` | `agent.spec.js` | `pwm_setpoint.hex`, loaded by the agent | The MCP server of the window (#76): the shell of the terminal, standing for the client, calls the tools with curl (required on PATH); the firmware runs, the button lights D13, the measure gives 75 %, the calls show in the journal and are counted on the Bench tab, "Let the agent drive" refuses a reset and keeps the reads, a scenario run opens in the Bench panel, a wrong token gets 401; a `circuit_edit` shows in the journal with its halo and is taken back by Undo and by Ctrl+Z (#134) |
| `UI-Terminal` | `terminal.spec.js` | none | The shell opens in the project directory in a native pseudoterminal; typed input, the size of the panel and Ctrl+C reach it; the session survives a new attach; closing it leaves the bench usable and a new session can start |
| `UI-Editor` | `editor.spec.js` | none | The sources editor (#56): open, edit and save; a clean buffer reloads after an external change; both versions and the recoverable local text for a buffer with edits; the Git changes a shell leaves (Linux only; its project directory is remade by `UI-Editor-Project`) |
| `UI-Foundry` | `foundry.spec.js` | built by the agent | The PWM correction loop of [docs/FOUNDRY.md](../../docs/FOUNDRY.md) (#61), in a project remade by `UI-Foundry-Project` (needs avr-gcc and Git): the shell, standing for the agent, applies `tests/foundry/1-setpoint-off.patch`, builds with `make -C firmware prebuilt` and runs `siliconforge bench`, which fails on D6 and loads the tested firmware in the window; the change is found in the editor diff, the failed run in the Bench panel with its measurement and trace; after `2-disconnect-oc0a.patch` the bench passes and a run from the window gives the same report |
| `UI-FoundryClient` | `foundry-client.spec.js` | built by the client | Opt-in (`-DSILICONFORGE_FOUNDRY_CLIENT=ON`, uses the account of the user): the exercise of docs/FOUNDRY.md with a real client in the terminal; its questions are relayed to an operator through `.siliconforge/relay/` of the project; once the bench passes, the diff, the run and a rerun from the window; delay and answers in `result.txt`. Kept in Xvfb (`GDK_BACKEND=x11`, no `WAYLAND_DISPLAY`) |
| `UI-TerminalClients` | `terminal-clients.spec.js` | none | Opt-in qualification: each agent client installed on the machine is opened, observed and closed (docs/TERMINAL.md); a client not installed is skipped |
| `UI-Files` | `files.spec.js` | `blink.hex` | Firmware and MCU description chosen through the page's file inputs, failures shown in the page (no `alert()`), typed `error.code` of `sf.selectMcu` / `sf.loadMcu` / `sf.load`, and a description and chip larger than 64 KiB. The system file dialog is not driven: the spec gives the input a `File` and dispatches `change`. Fixtures come from `firmware/prebuilt/blink.hex` and `mcus/atmega328p.json` |
| `UI-Instruments` | `instruments.spec.js` | `demo.hex` | The capture in the page: half-periods of D13 equal to within the firmware's own jitter, 7812.5 Hz PWM on D6 and its duty cycle at two points of the ramp, traces drawn on the canvas, single trigger on a recorded rising edge, cursors placed with the pointer, VCD export, capture restarted by a reset |
| `UI-Transient` | `transient.spec.js` | `demo.hex`, `--circuit rc-demo` | The transient model (#136): after a reset, the charge of 10 kΩ into 10 µF on A0 is a curve in the capture, through at least ten values and on the analytical exponential at 50 and 100 ms; the capacitor reports its voltage in the frames; the oscilloscope in each theme (`transient-rc-dark.png`, `transient-rc-light.png`) |
| `UI-Circuits` | `circuits.spec.js` | `counter.hex`, `--circuit seven-segment` | The 7-segment display shows each digit the firmware counts, the UART frames of D1 decode to the serial output at an auto-detected 9600 baud, typed errors of `setComponent`, an example switching circuit and firmware, buttons lighting the LED through the electrical model, a circuit chosen with the file input, a resistor outlined, stretched with the pointer up to its maximum length and refused beyond it, an invalid circuit reported with its JSON path, the short-circuit banner, a bare board for another MCU |
| `UI-Mcu` | `mcu.spec.js` | `blink.hex` | MCU descriptions: the catalog chip, a modified file sharing a catalog name, no repeated writes of the selector, exact server IDs, an ATmega168 chosen with the file input and running `blink`, the JSON path of an invalid description, a retried chip request, the generic pin labels of a chip without a circuit, the return to the catalog. Formerly a manual Playwright scenario |
| `UI-Catalog` | `catalog.spec.js` | none | The component catalog (#123): the categories and every type of `siliconForge.catalog()`, filed, sorted and cached; a preview of every type with a size of its own and no console error; a lit LED unlike a dark one, a property and the holes under a preview; the fallback with the initials of a type whose module throws, and its warning; every preview in both themes (`captures/catalog-dark.png`, `catalog-light.png`) |
| `UI-Tour` | `tour.spec.js` | built-in examples | Screenshots and a 4 s sequence of the real window (`captures/*.png`, `captures/demo/`): demo, oscilloscope, counter, SPI display, bench devices and pinout, each backed by an assertion. `UI-Agent` adds the terminal and the Bench panel of an agent session (`agent-*.png`). `build/tools/captures2gif` turns the sequence into the README animation |
| `UI-LedRealtime` | `led-realtime.spec.js` | `blink.hex` | At ×1, mean period 1 s ± 10 % on `performance.now()` over 4.5 s, no missed edge (each half-period 0.5 ± 0.15 s). One retry on failure for loaded CI machines |
| `UI-Saas` | `saas.spec.js` | built-in examples, `--saas` | The interface of the service (ADR 0012): the capabilities of the session (`sf.mode()`), no Terminal tab, no speed beyond real time, the functions it lacks unknown, uploads beyond the limits refused with a message that names them, the seeded sources and scenario |
| `UI-Sessions` | `sessions.spec.js` | built-in examples, `--saas` | The sessions by URL (#93): `/new/` hands out a session and redirects to `/s/<id>/`, the link shown and copied with its warning, an unknown identifier answered 404 with a page that offers a new session, `no-referrer`; an example loaded in a first session, a second session without it, the first found again by its URL with the same emulation, the root `/` leading to a new session, through `/lobby/gate.js`, which makes it leave before it connects (a root page the harness instrumented and lost made this test fail, #152). The window goes from page to page (`location.replace`, so that the last one can close it) and `sessionStorage` tells the specs where they are |
| `UI-SessionsFull` | `sessions-full.spec.js` | none, `--saas --max-sessions 1 --grace 1` | A second session refused while the first runs (503, a page that tries again), then opened once the first one, left without a page, stopped after its grace delay |

The JSON reports, including individual spec verdicts, are in
`build/tests/webfront-jasmine/UI-*/report.json`. Jasmine 7.0.2 is downloaded and verified at configuration; for offline
configuration, set `WEBFRONT_JASMINE_ARCHIVE_DIR` to a directory containing `jasmine-core-7.0.2.tgz`.
See WebFront's [consumer testing recipe](https://github.com/ambroise-leclerc/WebFront/blob/develop/docs/CONSUMER_TESTING.md).

The same API can be used by any browser automation tool (Playwright, WebDriver) to test a firmware's behaviour from
the outside.
