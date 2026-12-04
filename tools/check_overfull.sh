#!/bin/sh
# check_overfull.sh LOG [LIMIT]: fail if the LaTeX log reports a box more
# than LIMIT pt too big (default 3 pt, about 1 mm: within the iPad page's
# 6 mm column gap and 5.5 mm footer space, so invisible). Used by
# `make cheatsheet` on the iPad sheets, whose columns flow.
limit=${2:-3}
awk -v limit="$limit" '
  /^Overfull \\[hv]box \(/ {
    v = $3; sub(/^\(/, "", v); sub(/pt$/, "", v)
    if (v + 0 > limit) { print FILENAME ": " $0; bad = 1 }
  }
  END { exit bad }' "$1"
