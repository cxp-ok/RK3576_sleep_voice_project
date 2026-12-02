#!/bin/sh
# Read current audio state only. Does not open PCM streams or change controls.
export LC_ALL=C
card=${1:-rockchipes8388}

probe() {
    printf '\n$'
    printf ' %s' "$@"
    printf '\n'
    "$@"
    rc=$?
    [ "$rc" -eq 0 ] || printf '[exit %s]\n' "$rc"
    return 0
}

probe hostname
probe uname -a
probe cat /proc/asound/cards
probe arecord -l
probe aplay -l
probe amixer -c "$card" scontents
probe readlink /sys/bus/i2c/devices/3-0010/driver
printf '\nAudio kernel messages (permission errors are retained):\n'
dmesg_text=$(dmesg 2>&1)
rc=$?
if [ "$rc" -eq 0 ]; then
    printf '%s\n' "$dmesg_text" | grep -Ei 'asoc|alsa|es83|sai|codec|xrun|underrun|overrun' | tail -n 60
else
    printf '%s\n[exit %s]\n' "$dmesg_text" "$rc"
fi
