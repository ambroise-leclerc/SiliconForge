#!/bin/sh
# Prints the regular expression (ctest -R) of one share of the interface specs, so that the shares last about as long as
# each other (#135). The specs are listed by `ctest -N -L ui`; the longest are placed first, each in the lightest share.
# usage: ui_shard.sh <build directory> <share, from 1> <number of shares>
set -eu
build=$1 share=$2 shares=$3
here=$(cd "$(dirname "$0")" && pwd)
# The -Project tests are fixtures: CTest adds them to the share that needs them.
ctest --test-dir "$build" -N -L ui | sed -n 's/^ *Test *#[0-9]*: \(UI-.*\)$/\1/p' | grep -v -- '-Project$' |
    awk 'NR == FNR { if ($1 !~ /^#/) seconds[$1] = $2; next } { print (($1 in seconds) ? seconds[$1] : 8), $1 }' "$here/ui_durations.txt" - |
    sort -k1,1nr -k2,2 |
    awk -v share="$share" -v shares="$shares" '
        { best = 1; for (i = 2; i <= shares; ++i) if (load[i] < load[best]) best = i
          load[best] += $1; if (best == share) names = names (names == "" ? "" : "|") $2 }
        END { if (names == "") exit 1; print "^(" names ")$" }'
