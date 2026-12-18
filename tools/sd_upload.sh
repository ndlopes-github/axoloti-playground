#!/bin/sh
# Upload patches to the board's SD card without the GUI: the patcher's own
# Patch.UploadToSDCard (what "Upload to SD Card" runs: patch.bin,
# patch.bin_sram3, the file-depends unless size and date match, an .axp
# backup), after the start-up of its -runTest mode; then the card's file
# list is read back and each binary's size compared with the build's.
#   tools/sd_upload.sh patches/raw/raw_v1.axp ...
#   tools/sd_upload.sh start:patches/quartet/quartet_v1.axp   (also /start.bin)
# The GUI patcher must be closed (it holds the USB connection).
set -e
K=${KSOLOTI:-$HOME/.local/opt/ksoloti-1.1.0/ksoloti-1.1.0}
D=$(cd "$(dirname "$0")" && pwd)
B=${TMPDIR:-/tmp}/sd_upload.$(id -u)
mkdir -p "$B/classes" "$B/keep"
"$K/jre/bin/javac" -nowarn -cp "$K/Ksoloti.jar" -d "$B/classes" "$D/sd_upload/axoloti/SdUpload.java" 2>&1 | grep -v '^Note:' || true
args=""
for a in "$@"; do
  case "$a" in
    start:*) args="$args start:$(realpath "${a#start:}")" ;;
    *) args="$args $(realpath "$a")" ;;
  esac
done
cd "$K"
# shellcheck disable=SC2086
rc=0
"$K/jre/bin/java" -Xms256m -Xmx2g -Dsdup.keep="$B/keep" -cp "$K/Ksoloti.jar:$B/classes" axoloti.SdUpload $args > "$B/log" 2>&1 || rc=$?
tr -d "\000" < "$B/log" | grep -E "===|SEVERE|Failed|Uploading file|skipping" || true
exit $rc  # 0: every binary on the card has the build's size; full log in $B/log
