#!/bin/sh
# Marvel vs. Capcom 2 (arcade board, NAOMI) launcher for Pandory DX. Lives in <card>/roms_pandory/scripts/;
# the game is in <card>/pandory/mvc2/, its ROM in <card>/pandory/mvc2/roms/mvsc2/mvsc2.zip.
BIN_NAME="mvc2"
GAME_DIR=""
for DIR in \
    "/media/usb0/pandory/mvc2" \
    "/media/sdcard/pandory/mvc2" \
    "/mnt/sdcard/pandory/mvc2" \
    "/media/mmcblk1p1/pandory/mvc2"
do
    if [ -x "${DIR}/${BIN_NAME}" ]; then GAME_DIR="$DIR"; break; fi
done
if [ -z "$GAME_DIR" ]; then echo "ERROR: Could not find ${BIN_NAME}" >&2; exit 1; fi
cd "$GAME_DIR" || exit 1
for GOV in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
    echo performance > "$GOV" 2>/dev/null
done
# Test build: the log is on; an empty file named "nolog" in the game folder stops it.
MODE=arcade            # package.sh makes mvc2_dc.sh from this script: MODE=dc, the Dreamcast version
LOG="${GAME_DIR}/mvc2.log"
[ "$MODE" = dc ] && LOG="${GAME_DIR}/mvc2_dc.log"
[ -e "${GAME_DIR}/nolog" ] && LOG=/dev/null
echo "governor: $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null)" > "$LOG"
echo "stack limit: $(ulimit -s), $(grep -E 'MemAvailable|MemFree' /proc/meminfo 2>/dev/null | head -1)" >> "$LOG"
# Sound: the stock sound setup, then the stock card (SDL's "default" can be busy: confirmed on the device).
[ -x /usr/bin/av_config_hp.sh ] && /usr/bin/av_config_hp.sh --set-playback internal >/dev/null 2>&1
amixer cset name='Playback Path' 'HP' >/dev/null 2>&1
AUDIODEV=internal; export AUDIODEV
HOLD=""; for P in $(fuser /dev/snd/pcmC*p 2>/dev/null); do case "$P" in *[!0-9]*) continue;; esac; HOLD="$HOLD $P($(cat /proc/$P/comm 2>/dev/null))"; done
echo "audio: /tmp/alsa_device.cfg = $(cat /tmp/alsa_device.cfg 2>/dev/null), AUDIODEV=$AUDIODEV, card held by:${HOLD:- nobody}" >> "$LOG"
echo "volume: mixer at $(amixer cget name='Master Playback Volume' 2>/dev/null | sed -n 's/.*: values=//p')" >> "$LOG"
# The graphics chip and the memory at full speed too, where the kernel scales them (a slow clock is a late picture);
# as they were again when the game ends, also when it is stopped (the trap: this script goes on after it).
trap : TERM INT HUP
CLOCKS=""
for D in /sys/class/devfreq/*; do
    [ -e "$D/governor" ] || continue
    WAS="$(cat "$D/governor" 2>/dev/null) $(cat "$D/cur_freq" 2>/dev/null)"
    CLOCKS="$CLOCKS $D=${WAS%% *}"
    echo performance > "$D/governor" 2>/dev/null
    echo "devfreq: ${D##*/}: $WAS -> $(cat "$D/governor" 2>/dev/null) $(cat "$D/cur_freq" 2>/dev/null) (can: $(cat "$D/available_frequencies" 2>/dev/null))" >> "$LOG"
done
# The cabinet has no coin slot of its own wired for this game: free play (MVC2_FREEPLAY=0 for coins: 5 / 6 are P1 / P2 coin).
MVC2_FREEPLAY="${MVC2_FREEPLAY:-1}"; export MVC2_FREEPLAY
# Frame timing every few seconds in the log (a test build; comment out for a release).
MVC2_STATS="${MVC2_STATS:-300}"; export MVC2_STATS
HOME="$GAME_DIR" ./"$BIN_NAME" "--$MODE" "$@" >> "$LOG" 2>&1
EXIT_CODE=$?
for D in $CLOCKS; do echo "${D##*=}" > "${D%=*}/governor" 2>/dev/null; done
echo "${BIN_NAME} exit code: $EXIT_CODE (128 + n: killed by signal n)" >> "$LOG"
unset BIN_NAME GAME_DIR DIR GOV LOG MODE HOLD P D WAS CLOCKS
exit "$EXIT_CODE"
