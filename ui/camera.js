// The camera of the breadboard (#127, docs/CIRCUIT-EDITOR.md, "Naviguer dans le montage"): one state {x, y, scale},
// applied as the transform of the root group of the board (`board.world`), never as its viewBox. Zoom and pan are a
// transformation the browser composes: no part is drawn again while they change.
//
// The state is in the units of the viewBox of the <svg>: a point of the board (p) is at x + p.x * scale on the svg,
// and the svg itself is mapped to the screen by the browser. Every conversion of the page between the screen and the
// board goes through `world.getScreenCTM()`, which includes this transform (ui/breadboard.js: pointIn).
"use strict";

window.SiliconForgeCamera = (() => {
  const minScale = 0.25;
  const maxScale = 8;
  const step = 0.25;           // The keys and the buttons zoom by 25 points of scale
  const fitMargin = 24;        // Pixels around the circuit when it is fitted
  const edgeZone = 32;         // Pixels from the edge of the canvas where a drag scrolls the view
  const edgeSpeed = 700;       // Pixels per second at the very edge
  const visibleShare = 0.2;    // The view never loses the board: this much of it stays in sight
  const animationMs = 220;
  const inertiaMs = 200;
  const near = 3;              // Above this scale the holes show their names
  const far = 0.6;             // Below it the secondary labels fade
  const clamp = (value, low, high) => Math.min(high, Math.max(low, value));

  // Pure functions (tested without the DOM through SiliconForge.camera.math) ---------------------------------------
  /** Keeps at least `visibleShare` of the board (or of the view, if it is smaller) in sight. */
  const constrain = (state, board, view) => {
    const scale = state.scale;
    const need = (extent, space) => visibleShare * Math.min(extent * scale, space);
    // `origin` is where the view begins: a screen above the board moves it there.
    const fit = (offset, start, extent, origin, space) => {
      const low = offset + start * scale - origin;
      const high = low + extent * scale;
      const required = need(extent, space);
      if (high < required) return offset + (required - high);
      if (low > space - required) return offset - (low - (space - required));
      return offset;
    };
    return {scale, x: fit(state.x, board.x, board.width, view.x ?? 0, view.width), y: fit(state.y, board.y, board.height, view.y ?? 0, view.height)};
  };
  /** The state after a zoom by `factor` that leaves the point of the view `at` where it is. */
  const zoomAbout = (state, at, factor, low = minScale, high = maxScale) => {
    const scale = clamp(state.scale * factor, low, high);
    const ratio = scale / state.scale;
    return {scale, x: at.x - (at.x - state.x) * ratio, y: at.y - (at.y - state.y) * ratio};
  };
  /** The state that shows `rect` (in board units) whole in `view`, with `margin` view units around it. */
  const fitRect = (rect, view, margin, ceiling = maxScale) => {
    const width = Math.max(rect.width, 1);
    const height = Math.max(rect.height, 1);
    const scale = clamp(Math.min((view.width - 2 * margin) / width, (view.height - 2 * margin) / height), minScale, ceiling);
    return {scale, x: (view.x ?? 0) + (view.width - width * scale) / 2 - rect.x * scale, y: (view.y ?? 0) + (view.height - height * scale) / 2 - rect.y * scale};
  };
  /** A scale pushed beyond its limits resists: what is added past the limit counts for a fraction, and it springs back. */
  const resist = (scale) => (scale > maxScale ? maxScale * (scale / maxScale) ** 0.4 : scale < minScale ? minScale * (scale / minScale) ** 0.4 : scale);

  const create = ({tool = () => "select", dragging = () => false, selectionBox = () => null, announce = () => {}, onChange = () => {}, onResize = () => {}} = {}) => {
    const reduced = () => window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
    const memory = new Map();           // Circuit -> last state
    let board = null, key = "bare", abort = null;
    let state = {x: 0, y: 0, scale: 1};
    let resizes = null;   // Follows the size of the drawing on the screen: the handles keep theirs
    let animation = 0, inertia = 0, settleTimer = 0, edge = null, saveTimer = 0;
    let names = null;  // The layer of the names of the holes of this board
    let zoomNear = false, zoomFar = false;  // The classes of the svg for the scale
    let wheeled = -Infinity;  // When the wheel last moved or zoomed the view
    const storageKey = (id) => `siliconforge.camera.${id}`;

    const view = () => {
      const box = board.svg.viewBox.baseVal;
      return {x: box.x, y: box.y, width: box.width, height: box.height};
    };
    const boardRect = () => {
      const view_ = view();
      return {x: 0, y: view_.y, width: view_.width, height: view_.height};
    };
    /** Pixels of the screen per unit of the view (the svg is scaled to its container). */
    const pixel = () => board.svg.getScreenCTM()?.a || 1;
    /** A point of the screen in the units of the view. */
    const toView = (clientX, clientY) => {
      const matrix = board.svg.getScreenCTM();
      if (!matrix) return {x: 0, y: 0};
      const point = new DOMPoint(clientX, clientY).matrixTransform(matrix.inverse());
      return {x: point.x, y: point.y};
    };
    const centre = () => {
      const box = view();
      return {x: box.x + box.width / 2, y: box.y + box.height / 2};
    };
    /** The content of the view (the board and what hangs over it) fits whole at this scale: the wheel scrolls the page. */
    const fits = () => {
      const box = view();
      const content = contentBox();
      return box.width > 0 && content.width * state.scale <= box.width + 0.5 && content.height * state.scale <= box.height + 0.5;
    };

    // Applying the state ---------------------------------------------------------------------------------------------
    /** Pixels of the screen per unit of the board, for the handles that keep their size in pixels. The variable is set on
        the overlay that holds them, not on the <svg>: a variable is inherited, so changing it there restyles every part
        of the board at each image of a zoom. */
    const keepScreenSize = () => board.overlay.style.setProperty("--bb-screen", String(state.scale * pixel()));
    const apply = () => {
      if (!board) return;
      board.world.setAttribute("transform", `translate(${state.x} ${state.y}) scale(${state.scale})`);
      const svg = board.svg;
      keepScreenSize();
      // A class is written only when it changes: the rules that depend on it match every descendant, which a write
      // restyles even when it changes nothing (400 hole names, hidden, cost 5 ms an image on the Mega board).
      const [isNear, isFar] = [state.scale > near, state.scale < far];
      if (isNear !== zoomNear) svg.classList.toggle("bb-zoom-near", zoomNear = isNear);
      if (isFar !== zoomFar) svg.classList.toggle("bb-zoom-far", zoomFar = isFar);
      holeNames(state.scale > near);
      // The outline of a selection is a filter in board units: its radii follow the scale to stay as thick on the screen.
      for (const morphology of svg.querySelectorAll("feMorphology[data-radius]"))
        morphology.setAttribute("radius", String(Number(morphology.dataset.radius) / state.scale));
      onChange(state);
    };
    const publish = () => {
      apply();
      clearTimeout(saveTimer);
      saveTimer = setTimeout(save, 300);
    };
    const set = (next, {animate = false} = {}) => {
      if (!board) return;
      cancelAnimationFrame(animation);
      cancelAnimationFrame(inertia);
      animation = inertia = 0;
      const target = constrain({...next, scale: clamp(next.scale, minScale, maxScale)}, boardRect(), view());
      if (!animate || reduced()) { state = target; publish(); return; }
      const from = state, started = performance.now();
      const frame = (now) => {
        const t = clamp((now - started) / animationMs, 0, 1);
        const eased = 1 - (1 - t) ** 3;
        // The scale moves on a logarithmic path so that the point under the centre does not drift.
        const scale = from.scale * (target.scale / from.scale) ** eased;
        state = {scale, x: from.x + (target.x - from.x) * eased, y: from.y + (target.y - from.y) * eased};
        publish();
        animation = t < 1 ? requestAnimationFrame(frame) : 0;
      };
      animation = requestAnimationFrame(frame);
    };
    /** Zoom by `factor` around `at` (a point of the view); during a continuous gesture the limits resist, then give way. */
    const zoomAt = (at, factor, {animate = false, soft = false} = {}) => {
      if (!board) return;
      if (soft) {
        let next = zoomAbout(state, at, factor, minScale * 0.5, maxScale * 2);
        next = {...next, scale: resist(next.scale)};
        const ratio = next.scale / state.scale;
        state = constrain({scale: next.scale, x: at.x - (at.x - state.x) * ratio, y: at.y - (at.y - state.y) * ratio}, boardRect(), view());
        publish();
        clearTimeout(settleTimer);
        settleTimer = setTimeout(() => { if (state.scale < minScale || state.scale > maxScale) zoomSettle(at); }, 160);
        return;
      }
      set(zoomAbout(state, at, factor), {animate});
    };
    const zoomSettle = (at) => {
      const target = clamp(state.scale, minScale, maxScale);
      set(zoomAbout(state, at, target / state.scale), {animate: true});
    };
    const panBy = (dx, dy) => {   // In view units
      if (!board) return;
      state = constrain({...state, x: state.x + dx, y: state.y + dy}, boardRect(), view());
      publish();
    };

    // Fitting ----------------------------------------------------------------------------------------------------------
    const contentBox = () => {
      const box = board.world.getBBox();
      return {x: box.x, y: box.y, width: box.width, height: box.height};
    };
    const fit = (opts = {}) => {
      if (!board) return;
      const margin = fitMargin / pixel();
      // The circuit entire: the board, and what hangs over it. Never zoomed in beyond the size it has by default.
      set(fitRect(contentBox(), view(), margin, 1), opts);
    };
    const fitSelection = (opts = {}) => {
      if (!board) return;
      const rect = selectionBox();
      if (!rect) { fit(opts); return; }
      set(fitRect(rect, view(), fitMargin / pixel(), 4), opts);
    };
    const reset = (opts = {}) => {
      if (!board) return;
      const at = centre();
      set(zoomAbout(state, at, 1 / state.scale), opts);
    };
    const percent = () => Math.round(state.scale * 100);
    /** Zoom by a step of 25 points, centred on the selection, else on the centre of the view. */
    const stepBy = (direction, opts = {animate: true}) => {
      if (!board) return;
      const target = clamp(Math.round((state.scale + direction * step) / step) * step, minScale, maxScale);
      const rect = selectionBox();
      const at = rect ? (() => {
        const toView_ = (x, y) => ({x: state.x + x * state.scale, y: state.y + y * state.scale});
        return toView_(rect.x + rect.width / 2, rect.y + rect.height / 2);
      })() : centre();
      set(zoomAbout(state, at, target / state.scale), opts);
      announce(`Zoom ${Math.round(target * 100)}%`);
    };

    // Memory, per circuit and per person -------------------------------------------------------------------------------
    const save = () => {
      memory.set(key, {...state});
      try { localStorage.setItem(storageKey(key), JSON.stringify(state)); } catch { /* No storage: the view is not remembered */ }
    };
    const restore = () => {
      let saved = memory.get(key) ?? null;
      if (!saved) {
        try {
          const text = JSON.parse(localStorage.getItem(storageKey(key)) ?? "null");
          if (text && [text.x, text.y, text.scale].every(Number.isFinite)) saved = text;
        } catch { /* No storage */ }
      }
      // A circuit never seen is fitted to its content: it fits the view already, so the view stays as it is.
      state = saved ? constrain({...saved, scale: clamp(saved.scale, minScale, maxScale)}, boardRect(), view()) : {x: 0, y: 0, scale: 1};
    };

    // The names of the holes, drawn once, shown by a class beyond 300 % --------------------------------------------------
    /** The names of the holes: drawn once when the view first comes near, and in the drawing only while it is near. Hidden
        by a style they still cost the camera 5 ms an image on the Mega board (400 texts to restyle at each move). */
    const holeNames = (wanted) => {
      if (!wanted) { names?.remove(); return; }
      if (names?.isConnected) return;
      if (!names) {  // bind() forgets the layer of the previous drawing
        names = board.el("g", {class: "bb-hole-names", "aria-hidden": "true"});
        for (const row of board.rows) {
          for (let column = 1; column <= board.columns; ++column) {
            const spec = `${row}${column}`;
            if (!board.exists(board.parse(spec) ?? {})) continue;
            let at;
            try { at = board.hole(spec); } catch { continue; }
            board.el("text", {x: at.x + 2.5, y: at.y + 8, class: "bb-hole-name"}, names, spec);
          }
        }
      }
      const parts = board.world.querySelector(".bb-parts");
      if (parts) parts.before(names); else board.world.append(names);
    };

    // Gestures -------------------------------------------------------------------------------------------------------
    const pointers = new Map();   // The touches in use
    let pan = null;               // {pointerId, last: {x, y}, samples: []}
    let pinch = null;             // {distance, centre, ids}: the two fingers followed
    let lastPinchCentre = null;   // Where the last pinch was centred, in view units: the scale springs back around it
    const stopDrift = () => { cancelAnimationFrame(inertia); cancelAnimationFrame(animation); inertia = 0; animation = 0; };

    const startPan = (event) => {
      stopDrift();
      pan = {pointerId: event.pointerId, last: {x: event.clientX, y: event.clientY}, samples: [{t: event.timeStamp, x: event.clientX, y: event.clientY}]};
      board.svg.classList.add("ce-panning");
      try { board.container.setPointerCapture(event.pointerId); } catch { /* A synthetic pointer cannot be captured */ }
    };
    const movePan = (event) => {
      const k = pixel();
      panBy((event.clientX - pan.last.x) / k, (event.clientY - pan.last.y) / k);
      pan.last = {x: event.clientX, y: event.clientY};
      pan.samples.push({t: event.timeStamp, x: event.clientX, y: event.clientY});
      if (pan.samples.length > 6) pan.samples.shift();
    };
    const endPan = () => {
      const samples = pan?.samples ?? [];
      pan = null;
      board.svg.classList.remove("ce-panning");
      if (reduced() || samples.length < 2) return;
      // A short inertia: the speed of the last 80 ms, which fades in at most 200 ms.
      const last = samples.at(-1);
      const first = samples.find((sample) => last.t - sample.t <= 80) ?? samples[0];
      const span = last.t - first.t;
      if (span <= 0) return;
      let vx = (last.x - first.x) / span, vy = (last.y - first.y) / span;   // Pixels per millisecond
      if (Math.hypot(vx, vy) < 0.05) return;
      const started = performance.now();
      let before = started;
      const frame = (now) => {
        const t = (now - started) / inertiaMs;
        const dt = now - before;
        before = now;
        if (t >= 1) { inertia = 0; return; }
        const k = pixel();
        const fade = 1 - t;
        panBy(vx * dt * fade / k, vy * dt * fade / k);
        inertia = requestAnimationFrame(frame);
      };
      inertia = requestAnimationFrame(frame);
    };
    const startPinch = () => {
      const ids = [...pointers.keys()].slice(0, 2);
      const [a, b] = ids.map((id) => pointers.get(id));
      pinch = {ids, distance: Math.hypot(a.x - b.x, a.y - b.y) || 1, centre: {x: (a.x + b.x) / 2, y: (a.y + b.y) / 2}};
    };
    const movePinch = () => {
      // Two fingers are followed: when one of them leaves and another is down, the pinch starts again from the new pair.
      if (!pinch.ids.every((id) => pointers.has(id))) { startPinch(); return; }
      const [a, b] = pinch.ids.map((id) => pointers.get(id));
      const distance = Math.hypot(a.x - b.x, a.y - b.y) || 1;
      const middle = {x: (a.x + b.x) / 2, y: (a.y + b.y) / 2};
      lastPinchCentre = toView(pinch.centre.x, pinch.centre.y);
      zoomAt(lastPinchCentre, distance / pinch.distance, {soft: true});
      const k = pixel();
      panBy((middle.x - pinch.centre.x) / k, (middle.y - pinch.centre.y) / k);
      pinch = {ids: pinch.ids, distance, centre: middle};
    };

    const onPart = (target) => Boolean(target.closest?.("[data-id], .bb-chip, .bb-handle, .bb-handle-hit, [data-plate]"));
    /** What scrolls by itself under the pointer, over the board: a list of the palette, the inspector, the issues; or null. */
    const scrollerAt = (target) => {
      for (let element = target; element && element !== board.container; element = element.parentElement) {
        const style = getComputedStyle(element);
        const scrolls = (overflow) => overflow === "auto" || overflow === "scroll";
        if (scrolls(style.overflowY) && element.scrollHeight > element.clientHeight) return element;
        if (scrolls(style.overflowX) && element.scrollWidth > element.clientWidth) return element;
      }
      return null;
    };
    const bindEvents = () => {
      abort?.abort();
      abort = new AbortController();
      const options = {signal: abort.signal, capture: true};
      const host = board.container;
      host.addEventListener("wheel", (event) => {
        if (!event.ctrlKey && scrollerAt(event.target)) return;  // The wheel is for what scrolls under the pointer, not for the board beneath it
        if (event.target.closest?.(".pal-veil")) { event.preventDefault(); return; }  // A dialog covers the board, which stays still
        if (event.ctrlKey) {
          wheeled = performance.now();
          // Ctrl + wheel, or a pinch on a trackpad (which the browser sends as Ctrl + wheel): zoom under the pointer.
          event.preventDefault();
          const scale = event.deltaMode === 1 ? 0.05 : 0.0025;
          zoomAt(toView(event.clientX, event.clientY), Math.exp(-event.deltaY * scale), {soft: true});
          return;
        }
        if (fits()) return;   // The whole view is in sight: the wheel scrolls the page, as before
        event.preventDefault();
        wheeled = performance.now();
        stopDrift();
        const lines = event.deltaMode === 1 ? 16 : 1;
        const dx = event.shiftKey ? (event.deltaX || event.deltaY) : event.deltaX;
        const dy = event.shiftKey ? 0 : event.deltaY;
        const k = pixel();
        panBy(-dx * lines / k, -dy * lines / k);
      }, {...options, passive: false});
      host.addEventListener("pointerdown", (event) => {
        if (event.pointerType === "touch") {
          pointers.set(event.pointerId, {x: event.clientX, y: event.clientY});
          if (pointers.size === 2) {
            // Two fingers zoom and move: whatever the first one began is dropped.
            if (pan) { pan = null; board.svg.classList.remove("ce-panning"); }
            startPinch();
            event.stopImmediatePropagation();
            event.preventDefault();
            return;
          }
          if (pointers.size === 1 && tool() !== "wire" && (tool() === "hand" || !onPart(event.target)) && !event.target.closest?.(".ce-floating")) {
            // A finger in the void moves the view, and with the Hand tool anywhere on the board, a part included.
            event.stopImmediatePropagation();
            event.preventDefault();
            startPan(event);
          }
          return;
        }
        const handTool = tool() === "hand" && event.button === 0;
        if ((event.button === 1 || handTool) && event.target.closest?.("svg.breadboard")) {
          event.stopImmediatePropagation();
          event.preventDefault();
          startPan(event);
        }
      }, options);
      host.addEventListener("pointermove", (event) => {
        if (event.pointerType === "touch" && pointers.has(event.pointerId)) {
          pointers.set(event.pointerId, {x: event.clientX, y: event.clientY});
          if (pinch && pointers.size >= 2) { event.stopImmediatePropagation(); movePinch(); return; }
        }
        if (pan && event.pointerId === pan.pointerId) { event.stopImmediatePropagation(); movePan(event); return; }
        trackEdge(event);
      }, options);
      const release = (event) => {
        const wasPinching = pinch !== null && pointers.size >= 2;
        pointers.delete(event.pointerId);
        if (pointers.size < 2) { if (wasPinching) lastPinchCentre = pinch ? toView(pinch.centre.x, pinch.centre.y) : lastPinchCentre; pinch = null; }
        if (pointers.size === 0) setTimeout(() => { if (pointers.size === 0) lastPinchCentre = null; }, 400);  // A later gesture springs back around the view
        else if (pinch && !pinch.ids.every((id) => pointers.has(id))) startPinch();
        if (pan && event.pointerId === pan.pointerId) { event.stopImmediatePropagation(); endPan(); }
        if (event.type !== "pointermove" && !dragging()) edge = null;
        if (state.scale < minScale || state.scale > maxScale) { clearTimeout(settleTimer); zoomSettle(lastPinchCentre ?? centre()); }
      };
      host.addEventListener("pointerup", release, options);
      host.addEventListener("pointercancel", release, options);
      board.svg.addEventListener("dblclick", (event) => {
        // Double click in the void fits the circuit.
        if (event.target === board.svg || event.target.classList?.contains("bb-board") || event.target.classList?.contains("bb-channel")) {
          event.preventDefault();
          fit({animate: true});
        }
      });
    };

    // Dragging a part or a wire towards an edge scrolls the view by itself, faster the nearer the pointer is ---------------
    let edgeFrame = 0;
    const trackEdge = (event) => {
      if (!dragging() || event.pointerType === "touch" && pointers.size > 1) { edge = null; return; }
      if (event.synthetic) return;
      const box = board.svg.getBoundingClientRect();
      const push = (distance) => (distance < edgeZone ? (edgeZone - Math.max(distance, 0)) / edgeZone : 0);
      const vx = push(event.clientX - box.left) - push(box.right - event.clientX);
      const vy = push(event.clientY - box.top) - push(box.bottom - event.clientY);
      edge = vx || vy ? {event, vx, vy} : null;
      if (edge && !edgeFrame) {
        let before = performance.now();
        const frame = (now) => {
          edgeFrame = 0;
          if (!edge || !dragging()) { edge = null; return; }
          const dt = Math.min(now - before, 50);
          before = now;
          const k = pixel();
          const before_ = {...state};
          panBy(edge.vx * edgeSpeed * dt / 1000 / k, edge.vy * edgeSpeed * dt / 1000 / k);
          if (before_.x !== state.x || before_.y !== state.y) {
            // The part dragged follows the view: the pointer has not moved, the board under it has.
            const source = edge.event;
            const move = new PointerEvent("pointermove", {bubbles: true, cancelable: true, pointerId: source.pointerId, pointerType: source.pointerType,
                                                          clientX: source.clientX, clientY: source.clientY, buttons: source.buttons, isPrimary: source.isPrimary});
            move.synthetic = true;
            board.svg.dispatchEvent(move);
          }
          edgeFrame = requestAnimationFrame(frame);
        };
        edgeFrame = requestAnimationFrame(frame);
      }
    };

    return {
      /** Takes over a new drawing of the board: the state of the circuit is read back (memory, else the storage). */
      bind(next, circuitKey) {
        board = next;
        zoomNear = zoomFar = false;  // A new svg carries no class, nor names
        names = null;
        if (circuitKey !== key) { if (abort) save(); key = circuitKey; }
        // The radii of the outline filter are those of the scale 1: they are kept to be divided by the scale.
        for (const morphology of board.svg.querySelectorAll("feMorphology:not([data-radius])")) morphology.dataset.radius = morphology.getAttribute("radius");
        restore();
        apply();
        resizes?.disconnect();
        if (typeof ResizeObserver === "function") {
          resizes = new ResizeObserver(() => { keepScreenSize(); onResize(); });
          resizes.observe(board.svg);
        }
        bindEvents();
      },
      /** The state, a copy. */
      get state() { return {...state}; },
      get percent() { return percent(); },
      set,
      zoomAt: (at, factor, opts) => zoomAt(at, factor, opts),
      /** Zooms by `factor` around a point of the screen. */
      zoomAtScreen: (clientX, clientY, factor, opts = {}) => zoomAt(toView(clientX, clientY), factor, opts),
      stepIn: (opts) => stepBy(1, opts),
      stepOut: (opts) => stepBy(-1, opts),
      fit,
      fitSelection,
      reset,
      /** Brings `rect` (board units) in sight, centred, zooming out when it does not fit but never in. */
      show(rect, opts = {}) {
        if (board && rect) set(fitRect(rect, view(), fitMargin / pixel(), state.scale), opts);
      },
      panBy,
      get drifting() { return Boolean(edge); },
      /** Ends a drag of the view now (the tool changed under it); nothing when there is none. */
      cancelPan() {
        if (!pan) return;
        try { board.container.releasePointerCapture(pan.pointerId); } catch { /* Already released */ }
        pan = null;
        board.svg.classList.remove("ce-panning");
      },
      /** Whether the person is handling the view now (a pan, a pinch, an animation): the agent's edits do not move it then. */
      get touched() { return Boolean(pan || pinch || edge || animation || inertia) || performance.now() - wheeled < 1000; },
      /** The key of the camera: true when it was used. */
      key(event) {
        if (!board || event.altKey) return false;
        const command = event.ctrlKey || event.metaKey;
        if (command) {
          if (event.key === "=" || event.key === "+") { event.preventDefault(); stepBy(1); return true; }
          return false;
        }
        if (event.key === "+" || event.key === "=") { event.preventDefault(); stepBy(1); return true; }
        if (event.key === "-" || event.key === "_") { event.preventDefault(); stepBy(-1); return true; }
        // Shift tells the two apart, not the case of the letter: Caps Lock would swap them.
        if (event.key === "f" || event.key === "F") { event.preventDefault(); (event.shiftKey ? fitSelection : fit)({animate: true}); return true; }
        return false;
      },
      toView,
    };
  };

  return {create, math: {constrain, zoomAbout, fitRect, resist, limits: {minScale, maxScale, step}}};
})();
