#!/bin/sh
# Requires the image period of 60 Hz (median interval of 17 ms at most) of the three specs that measure it. To be run on a
# machine with a GPU, in its desktop session: it opens windows, which must stay visible. Linux, after a build.
# usage: tests/ui/measure-frame-period.sh [build directory]
set -eu
tests=$(cd "$(dirname "$0")" && pwd)
build=$(cd "${1:-$tests/../../build}" && pwd)
jasmine=$build/tests/webfront-jasmine/package/package/lib/jasmine-core/jasmine.js
if [ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then echo "No desktop session." >&2; exit 2; fi
# A blanked or locked screen delivers no frame to the window: every wait then expires. Refuse, rather than measure nothing.
if command -v gdbus > /dev/null 2>&1 \
    && gdbus call --session --dest org.gnome.ScreenSaver --object-path /org/gnome/ScreenSaver --method org.gnome.ScreenSaver.GetActive 2> /dev/null | grep -q true; then
    echo "The screen saver is active: the window receives no frame. Unlock the session and run again." >&2; exit 2
fi
# The idle delay of the session must not blank the screen during the passes (the three specs take about a minute).
inhibit=""
if command -v gnome-session-inhibit > /dev/null 2>&1; then inhibit="gnome-session-inhibit --inhibit idle --reason SiliconForge-frame-period"
elif command -v systemd-inhibit > /dev/null 2>&1; then inhibit="systemd-inhibit --what=idle --why=SiliconForge-frame-period"; fi
status=0
for spec in circuit-editor-view circuit-editor-mcu-board circuit-editor-load; do
    out=$(mktemp -d)
    printf '{"files":["%s","%s","%s","%s"],"captures":"%s/captures","report":"%s/report.json"}\n' \
        "$jasmine" "$tests/frame-period.js" "$tests/$spec.spec.js" "$tests/frame-period-report.js" "$out" "$out" > "$out/config.json"
    env WEBFRONT_JASMINE_CONFIG="$out/config.json" WEBFRONT_JASMINE_HOST= XDG_DATA_HOME="$out/data" XDG_CACHE_HOME="$out/cache" \
        $inhibit timeout 300 "$build/tests/siliconforge_ui_test" --port 0 "$build/firmware/blink.hex" > "$out/log" 2>&1 || true
    # The report carries only the failures: the measures are the message of the spec "reports the measures", which fails on
    # purpose (frame-period-report.js); any other failure is a real one.
    failures=$(sed -n 's/.*"failures":\[\(.*\)\],"incomplete".*/\1/p' "$out/report.json" 2>/dev/null | sed 's/","/"\n"/g')
    echo "$spec:"
    echo "$failures" | grep 'reports the measures' | sed 's/^"[^"]*reports the measures: /  measures: /; s/"$//' || true
    real=$(echo "$failures" | grep -v 'reports the measures' | grep . || true)
    if [ -n "$real" ] || ! echo "$failures" | grep -q 'reports the measures' || ! grep -q '"incomplete":""' "$out/report.json"; then
        echo "$real" | sed 's/^"//; s/"$//; s/^/  FAILED: /'; echo "  see $out"; status=1
    else rm -rf "$out"; fi
done
exit $status
