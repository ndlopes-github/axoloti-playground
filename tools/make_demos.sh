#!/usr/bin/env bash
# The sound demos in docs/audio/ (per patch: its presets, then a tour of its
# controls, *_tour; groove also perform, jazz, jungle, soul and hiphop): every
# patch rendered on the host with the board's code (tests/render_*), the
# presets joined in pad order, each file normalised to a -1 dBFS peak
# (levels between presets kept) and encoded as MP3 (LAME VBR quality 4).
# Needs ffmpeg (with libmp3lame) and bc.   make demos
set -euo pipefail
export LC_ALL=C
R=$(cd "$(dirname "$0")/.." && pwd)
S=$(mktemp -d)
trap 'rm -rf "$S"' EXIT
cd "$R"
make -s render render_grains render_groove render_aeolian render_raw render_dexed render_west render_quartet_presets \
  render_pads render_strings render_duo render_soliton render_dream render_plate render_howl render_colony render_grit
mkdir -p "$S/raw" "$S/grains" "$S/grains_tour" "$S/aeolian" "$S/soliton" docs/audio

./tests/render_quartet_presets "$S/quartet.wav" > /dev/null
./tests/render_raw "$S/raw" > /dev/null
./tests/render_dexed "$S/dexed.wav" > /dev/null
./tests/render_groove "$S/groove_demo.wav" objects/kit_bb 0 demo > /dev/null
./tests/render_groove "$S/groove_tour.wav" objects/kit_bb 0 tour > /dev/null
# banks 2-4 (jungle and drum and bass; soul, funk, hip-hop and broken beat;
# hip-hop and trip-hop) on the repo's kit: on the board their pads come from
# /kit2 ... /kit4 on the card, which the repo cannot hold (each pad falls back
# to the first kit's; pad 11 plays its snap where those kits have a sound of their own)
./tests/render_groove "$S/groove_jungle.wav" objects/kit_bb 0 jungle > /dev/null
./tests/render_groove "$S/groove_soul.wav" objects/kit_bb 0 soul > /dev/null
./tests/render_groove "$S/groove_hiphop.wav" objects/kit_bb 0 hiphop > /dev/null
./tests/render_freak "$S/freak.wav" presets > /dev/null  # seeds by voice order (lib/freak_voice.h): repeatable
./tests/render_grains "$S/grains" > /dev/null
./tests/render_aeolian "$S/aeolian" > /dev/null
./tests/render_west "$S/westcoast.wav" > /dev/null
./tests/render_pads "$S/pads.wav" > /dev/null
./tests/render_strings "$S/strings.wav" > /dev/null
./tests/render_duo "$S/duo.wav" > /dev/null
./tests/render_soliton "$S/soliton" > /dev/null  # its own phrase: C3, then G3 and C4 over it
./tests/render_dream "$S/dream.wav" > /dev/null    # through its delay and reverb (needs the firmware tree)
./tests/render_plate "$S/plate.wav" > /dev/null
./tests/render_howl "$S/howl.wav" > /dev/null
./tests/render_colony "$S/colony.wav" > /dev/null  # prism left the switcher (make demo_prism keeps its demo)
./tests/render_grit "$S/grit.wav" > /dev/null          # with its own delay, reverb and flanger (the presets send to them)
# The tours: one take per patch, the controls moving as a hand moves them
# (every move the MIDI the Launchkey sends, through the controller).
./tests/render_quartet_presets "$S/quartet_tour.wav" tour > /dev/null
./tests/render_raw "$S/raw" tour > /dev/null                     # raw/raw_tour.wav
./tests/render_duo "$S/duo_tour.wav" tour > /dev/null
./tests/render_strings "$S/strings_tour.wav" tour > /dev/null
./tests/render_dexed "$S/dexed_tour.wav" tour > /dev/null          # needs the repo root: objects/dexed_syx
./tests/render_freak "$S/freak_tour.wav" tour > /dev/null
./tests/render_west "$S/westcoast_tour.wav" tour > /dev/null
./tests/render_pads "$S/pads_tour.wav" tour > /dev/null
./tests/render_groove "$S/groove_perform.wav" objects/kit_bb 0 perform > /dev/null
./tests/render_groove "$S/groove_jazz.wav" objects/kit_bb 0 jazz > /dev/null
./tests/render_grains "$S/grains_tour" objects/grains_wav tour > /dev/null  # grains_tour/grains_tour.wav
./tests/render_aeolian "$S/aeolian" tour > /dev/null             # aeolian/aeolian_tour.wav
./tests/render_soliton "$S/soliton" tour > /dev/null             # soliton/soliton_tour.wav
./tests/render_dream "$S/dream_tour.wav" tour > /dev/null
./tests/render_plate "$S/plate_tour.wav" tour > /dev/null
./tests/render_howl "$S/howl_tour.wav" tour > /dev/null
./tests/render_colony "$S/colony_tour.wav" tour > /dev/null
./tests/render_grit "$S/grit_tour.wav" objects/kit_grit tour > /dev/null

join() {  # out.wav, seconds kept of each (0: all), files...
    local out=$1 trim=$2; shift 2
    local args=() filt="" n=0 i
    for f in "$@"; do args+=(-i "$f"); n=$((n + 1)); done
    for ((i = 0; i < n; i++)); do
        if [ "$trim" != 0 ]; then
            filt+="[$i:a]atrim=0:$trim,afade=t=out:st=$(echo "$trim - 0.8" | bc):d=0.8[a$i];"
        else
            filt+="[$i:a]anull[a$i];"
        fi
    done
    for ((i = 0; i < n; i++)); do filt+="[a$i]"; done
    ffmpeg -hide_banner -loglevel error -y "${args[@]}" -filter_complex "${filt}concat=n=$n:v=0:a=1[o]" -map "[o]" "$out"
}
encode() {  # in.wav, name
    local mx gain
    mx=$(ffmpeg -hide_banner -i "$1" -af volumedetect -f null - 2>&1 | sed -n 's/.*max_volume: \(-\{0,1\}[0-9.]*\) dB/\1/p')
    gain=$(echo "-1 - ($mx)" | bc -l)
    ffmpeg -hide_banner -loglevel error -y -i "$1" -af "volume=${gain}dB" -codec:a libmp3lame -q:a 4 -map_metadata -1 "docs/audio/$2.mp3"
    printf "docs/audio/%-16s peak %6s dB, gain %+5.1f dB, %5.1f s\n" "$2.mp3" "$mx" "$gain" \
        "$(ffprobe -v error -show_entries format=duration -of csv=p=0 "docs/audio/$2.mp3")"
}
join "$S/raw_all.wav" 0 "$S"/raw/raw_preset_{0..7}.wav
join "$S/grains_all.wav" 0 "$S"/grains/grains_preset_{0..7}.wav
join "$S/aeolian_all.wav" 12 "$S"/aeolian/aeolian_preset_{0..7}.wav
join "$S/soliton_all.wav" 0 "$S"/soliton/soliton_preset_{0..7}.wav
encode "$S/quartet.wav" quartet
encode "$S/raw_all.wav" raw
encode "$S/dexed.wav" dexed
encode "$S/groove_demo.wav" groove_demo
encode "$S/groove_tour.wav" groove_tour
encode "$S/groove_jungle.wav" groove_jungle
encode "$S/groove_soul.wav" groove_soul
encode "$S/groove_hiphop.wav" groove_hiphop
encode "$S/freak.wav" freak
encode "$S/grains_all.wav" grains
encode "$S/aeolian_all.wav" aeolian
encode "$S/westcoast.wav" westcoast
encode "$S/pads.wav" pads
encode "$S/strings.wav" strings
encode "$S/duo.wav" duo
encode "$S/soliton_all.wav" soliton
encode "$S/dream.wav" dream
encode "$S/plate.wav" plate
encode "$S/howl.wav" howl
encode "$S/colony.wav" colony
encode "$S/grit.wav" grit
encode "$S/quartet_tour.wav" quartet_tour
encode "$S/raw/raw_tour.wav" raw_tour
encode "$S/duo_tour.wav" duo_tour
encode "$S/strings_tour.wav" strings_tour
encode "$S/dexed_tour.wav" dexed_tour
encode "$S/freak_tour.wav" freak_tour
encode "$S/westcoast_tour.wav" westcoast_tour
encode "$S/pads_tour.wav" pads_tour
encode "$S/groove_perform.wav" groove_perform
encode "$S/groove_jazz.wav" groove_jazz
encode "$S/grains_tour/grains_tour.wav" grains_tour
encode "$S/aeolian/aeolian_tour.wav" aeolian_tour
encode "$S/soliton/soliton_tour.wav" soliton_tour
encode "$S/dream_tour.wav" dream_tour
encode "$S/plate_tour.wav" plate_tour
encode "$S/howl_tour.wav" howl_tour
encode "$S/colony_tour.wav" colony_tour
encode "$S/grit_tour.wav" grit_tour
make -s demo_chop  # the loop sculptor on its starter kit (mk/chop.mk); runs make_peaks.sh too
tools/make_peaks.sh  # the listening page's waveforms and durations (docs/index.html)
