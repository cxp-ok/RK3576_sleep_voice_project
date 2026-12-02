#!/bin/sh
# Read-only evidence from the running Linux image. Print unavailable checks as-is.
export LC_ALL=C

section() {
    printf '\n=== %s ===\n' "$1"
}

probe() {
    printf '\n$'
    printf ' %s' "$@"
    printf '\n'
    if command -v "$1" >/dev/null 2>&1; then
        "$@"
        status=$?
        if [ "$status" -ne 0 ]; then
            printf '[exit %s]\n' "$status"
        fi
    else
        printf '[command unavailable: %s]\n' "$1"
    fi
}

dt_property() {
    printf '%s:\n' "$1"
    if [ -r "/proc/device-tree/$1" ]; then
        tr '\000' '\n' < "/proc/device-tree/$1"
    else
        printf '[not readable or absent]\n'
    fi
}

section 'System and board'
probe id -un
probe uname -a
probe cat /etc/os-release
dt_property model
dt_property compatible
probe awk '/^MemTotal:|^MemAvailable:|^SwapTotal:/' /proc/meminfo
probe lsblk -o NAME,TYPE,SIZE,FSTYPE,MOUNTPOINT
probe findmnt -no SOURCE,FSTYPE /
probe getconf GNU_LIBC_VERSION

section 'Network addresses'
probe ip -br addr

section 'Sound enumeration'
probe cat /proc/asound/cards
probe arecord -l
probe aplay -l

section 'NPU driver and runtime evidence'
for entry in /sys/module/rknpu /sys/module/rknpu_driver /sys/class/devfreq/*npu* /sys/bus/platform/drivers/*npu* /dev/rknpu* /dev/accel/accel*; do
    if [ -e "$entry" ]; then
        printf '%s\n' "$entry"
    fi
done
for version in /sys/module/rknpu/version /sys/kernel/debug/rknpu/version; do
    if [ -r "$version" ]; then
        probe cat "$version"
    else
        printf '%s: [not readable or absent]\n' "$version"
    fi
done
if command -v ldconfig >/dev/null 2>&1; then
    printf '\nMatching dynamic linker cache entries:\n'
    ldconfig -p | grep -Ei 'rknn|rkllm' || printf '[no matching cache entries]\n'
else
    printf '[command unavailable: ldconfig]\n'
fi
probe sh -c 'dmesg_output=$(dmesg) || exit "$?"; printf "%s\n" "$dmesg_output" | grep -Ei "rknpu|rockchip.*npu|asoc|alsa|codec" | tail -n 25'

section 'Existing development tools'
for tool in gcc g++ aarch64-linux-gnu-gcc cmake python3 dtc; do
    if command -v "$tool" >/dev/null 2>&1; then
        command -v "$tool"
        "$tool" --version | head -n 1
    else
        printf '[command unavailable: %s]\n' "$tool"
    fi
done
