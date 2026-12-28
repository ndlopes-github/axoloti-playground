#!/usr/bin/env bash
# The waveforms on the listening page (docs/index.html): for every demo in
# docs/audio/*.mp3, N bars, each the peak |x| of its 1/N of the file (mono
# mix, decoded at 8 kHz: a peak per bar, not a spectrum, so the rate only has
# to be fast enough to catch the envelope), scaled so the file's loudest bar
# is 1, two decimals; and each file's duration in seconds. Written to
# docs/audio/peaks.js as window.PEAKS = {"name": [...], ...} and
# window.DURATIONS = {"name": seconds, ...}; a script, not JSON, so the page
# also works opened from the disk (file:// forbids fetch). make_demos.sh
# runs it. Needs ffmpeg, ffprobe and od.   tools/make_peaks.sh
set -euo pipefail
export LC_ALL=C
R=$(cd "$(dirname "$0")/.." && pwd)
N=160
out="$R/docs/audio/peaks.js"
names=()
for f in "$R"/docs/audio/*.mp3; do
    n=$(basename "$f" .mp3)
    case "$n" in  # prism (make demo_prism), soliton (2026-12-17) and plate (2026-12-28) left the switcher
        prism | soliton | soliton_tour | plate | plate_tour) ;;
        *) names+=("$n") ;;
    esac
done
{
    printf 'window.PEAKS = {\n'
    sep=""
    for n in "${names[@]}"; do
        printf '%s"%s": [' "$sep" "$n"
        sep=$',\n'
        ffmpeg -hide_banner -loglevel error -i "$R/docs/audio/$n.mp3" -ac 1 -ar 8000 -f s16le - | od -An -v -td2 -w2 |
            awk -v n=$N '{ x = $1 < 0 ? -$1 : $1; s[NR] = x } END {
                for (i = 0; i < n; i++) {
                    a = int(i * NR / n) + 1; b = int((i + 1) * NR / n); m = 0
                    for (j = a; j <= b; j++) if (s[j] > m) m = s[j]
                    p[i] = m; if (m > top) top = m
                }
                for (i = 0; i < n; i++) printf "%s%.2f", (i ? "," : ""), (top > 0 ? p[i] / top : 0)
            }'
        printf ']'
    done
    printf '\n};\nwindow.DURATIONS = {'
    sep=""
    for n in "${names[@]}"; do
        printf '%s"%s": %.2f' "$sep" "$n" "$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$R/docs/audio/$n.mp3")"
        sep=", "
    done
    printf '};\n'
} > "$out.tmp"
mv "$out.tmp" "$out"
echo "$out: ${#names[@]} demos, $N bars each"
