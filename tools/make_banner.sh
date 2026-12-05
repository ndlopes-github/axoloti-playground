#!/usr/bin/env bash
# The README's banner, docs/img/banner-light.svg and banner-dark.svg: the
# title and the sixteen PATCH pads in their two rows (top 1-8, bottom 9-16),
# named from patches/slots.txt (a free slot "-" stays a grey pad), coloured as
# on the listening page (docs/index.html: hue (slot - 1) x 22.5 + 8 degrees,
# saturation 62 / 70 %, lightness 46 / 64 % light / dark).
#   tools/make_banner.sh
set -euo pipefail
export LC_ALL=C
R=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$R/docs/img"
names=$(sed -e 's/#.*//' -e 's/[[:space:]]//g' "$R/patches/slots.txt" | awk 'NF' | head -16 | sed -e 's/_v[0-9]*$//')
for theme in light dark; do
    echo "$names" | awk -v theme="$theme" '
    { name[NR] = $1 }
    END {
        if (theme == "light") { bg = "#f6f6f3"; ink = "#18181b"; ink2 = "#52525b"; padink = "#ffffff"; s = 62; l = 46; free = "#d6d6cf" }
        else                  { bg = "#0f0f12"; ink = "#f3f3f5"; ink2 = "#b4b4bd"; padink = "#121216"; s = 70; l = 64; free = "#34343c" }
        W = 1200; H = 372; pw = 128; ph = 76; gap = 12; x0 = (W - (8 * pw + 7 * gap)) / 2; y0 = 172
        printf "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" width=\"%d\" height=\"%d\" role=\"img\" aria-label=\"axoloti-playground: sixteen instruments on the PATCH pads\">\n", W, H, W, H
        printf "<defs><linearGradient id=\"g\" gradientUnits=\"userSpaceOnUse\" x1=\"280\" x2=\"640\" y1=\"0\" y2=\"0\"><stop offset=\"0\" stop-color=\"hsl(190 75%% %d%%)\"/><stop offset=\".55\" stop-color=\"hsl(265 70%% %d%%)\"/><stop offset=\"1\" stop-color=\"hsl(330 75%% %d%%)\"/></linearGradient></defs>\n", l, l, l
        printf "<rect width=\"%d\" height=\"%d\" rx=\"24\" fill=\"%s\"/>\n", W, H, bg
        printf "<g font-family=\"system-ui, -apple-system, Segoe UI, Roboto, Helvetica, Arial, sans-serif\">\n"
        printf "<text x=\"%d\" y=\"86\" font-size=\"58\" font-weight=\"750\" letter-spacing=\"-1.5\" fill=\"%s\">axoloti-<tspan fill=\"url(#g)\">playground</tspan></text>\n", x0, ink
        printf "<text x=\"%d\" y=\"126\" font-size=\"21\" fill=\"%s\">Sixteen instruments for one Axoloti Core, played and switched from a Launchkey 49</text>\n", x0, ink2
        for (k = 1; k <= 16; k++) {
            row = k <= 8 ? 0 : 1; col = (k - 1) % 8
            x = x0 + col * (pw + gap); y = y0 + row * (ph + gap)
            n = name[k]; isfree = (n == "" || n == "-")
            h = int((k - 1) * 22.5 + 8) % 360
            fill = isfree ? free : sprintf("hsl(%d %d%% %d%%)", h, s, l)
            pi = (h >= 35 && h <= 175) ? "#18181b" : padink  # dark text on the yellows and greens
            printf "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" rx=\"12\" fill=\"%s\"/>\n", x, y, pw, ph, fill
            printf "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"4\" rx=\"2\" fill=\"#000\" fill-opacity=\".16\"/>\n", x + 8, y + ph - 6, pw - 16
            printf "<text x=\"%d\" y=\"%d\" font-size=\"15\" font-weight=\"700\" fill=\"%s\" fill-opacity=\".8\">%d</text>\n", x + 12, y + 24, pi, k
            if (!isfree) printf "<text x=\"%d\" y=\"%d\" font-size=\"17.5\" font-weight=\"650\" fill=\"%s\">%s</text>\n", x + 12, y + 56, pi, n
        }
        printf "</g>\n</svg>\n"
    }' > "$R/docs/img/banner-$theme.svg"
done
echo "docs/img/banner-light.svg, docs/img/banner-dark.svg: $(echo "$names" | wc -l) slots"
