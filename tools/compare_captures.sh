#!/usr/bin/env bash
# Compares a directory of captures (tools/headless_check.sh output) with a
# reference directory, capture by capture (attic/releases-v0.2.0-v0.2.7.md, v0.2.5).
#
# usage: tools/compare_captures.sh REF_DIR NEW_DIR
#
# Each capture is reported as identical, as differing invisibly (every
# differing pixel's colour is within a pixel in the other image, or the
# pixels left form no cluster of 4 or more: imgdiff.py --tolerant 1
# --cluster 4), or as VISIBLE, with its largest clusters. Exact pixel
# counts are always printed: identity is still the information a
# regression shows first. Nothing is masked: the compared captures show no
# text panels (versions.md v0.2.7 step d), so no coordinates live here.
# Exits 1 if any capture differs visibly or is missing.
set -uo pipefail
REF="$1"
NEW="$2"
DIFF="$(dirname "$0")/imgdiff.py"

one() {  # capture file name
    local n="${1%.png}" out
    if [ ! -f "$NEW/$1" ]; then echo "MISSING $n"; return 1; fi
    if out=$(python3 -I "$DIFF" "$REF/$1" "$NEW/$1" --tolerant 1 --cluster 4); then
        case "$out" in
            "max per-channel difference 0/255"*) echo "identical $n" ;;
            *) echo "invisible $n: $(echo "$out" | head -1)" ;;
        esac
    else
        echo "VISIBLE $n: $(echo "$out" | sed 's/^  //' | paste -sd'|' | sed 's/|/ | /g')"
        return 1
    fi
}
export -f one
export REF NEW DIFF

fail=0
for f in "$REF"/*.png; do basename "$f"; done | xargs -P 4 -I{} bash -c 'one {}' | sort || fail=1
exit $fail
