#!/usr/bin/env bash
# Replays the pictures of the circuit editor guide (docs/CIRCUIT-EDITOR.md, #154) in the real window and copies them to
# docs/images/editor/. Usage: tools/editor-captures.sh [build-directory]   (default: build, already configured and built)
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
build=${1:-$root/build}
out=$root/docs/images/editor
captures=$build/tests/webfront-jasmine
mkdir -p "$out"
cmake --build "$build" -j8
(cd "$build" && ctest --output-on-failure -R '^(UI-EditorCaptures|UI-Catalog|UI-CircuitEditorPalette|UI-CircuitEditorMcuBoard)$')
cp "$captures"/UI-EditorCaptures/captures/*.png "$out"/
cp "$captures"/UI-Catalog/captures/catalog-{dark,light}.png \
   "$captures"/UI-CircuitEditorPalette/captures/palette-{dark,light}.png \
   "$captures"/UI-CircuitEditorMcuBoard/captures/mega-{dark,light}.png "$out"/
ls -l "$out"
