#!/bin/sh
# Requires the image period of 60 Hz (median interval of 17 ms at most) of the three specs that measure it. To be run on a
# machine with a GPU, in its desktop session: it opens windows, which must stay visible. Linux, after a build.
# usage: tests/ui/measure-frame-period.sh [build directory]
set -eu
tests=$(cd "$(dirname "$0")" && pwd)
build=$(cd "${1:-$tests/../../build}" && pwd)
jasmine=$build/tests/webfront-jasmine/package/package/lib/jasmine-core/jasmine.js
if [ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then echo "No desktop session." >&2; exit 2; fi
status=0
for spec in circuit-editor-view circuit-editor-mcu-board circuit-editor-load; do
    out=$(mktemp -d)
    printf '{"files":["%s","%s","%s"],"captures":"%s/captures","report":"%s/report.json"}\n' \
        "$jasmine" "$tests/frame-period.js" "$tests/$spec.spec.js" "$out" "$out" > "$out/config.json"
    env WEBFRONT_JASMINE_CONFIG="$out/config.json" WEBFRONT_JASMINE_HOST= XDG_DATA_HOME="$out/data" XDG_CACHE_HOME="$out/cache" \
        timeout 300 "$build/tests/siliconforge_ui_test" --port 0 "$build/firmware/blink.hex" > "$out/log" 2>&1 || true
    grep -hE "200 parts:|Mega board:|drag of 20:|opened in|undo of" "$out/log" || true
    echo "$spec: $(cat "$out/report.json" 2>/dev/null || echo "no report, see $out/log")"
    if grep -q '"status":"passed"' "$out/report.json" 2>/dev/null; then rm -rf "$out"; else status=1; fi
done
exit $status
