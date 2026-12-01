#!/bin/sh
# Flash a boot image to an SM-G900F booted into TWRP. Verifies by SHA-256.
# usage: klte_flash.sh flash <boot.img>
set -eu
BOOT=/dev/block/platform/msm_sdcc.1/by-name/boot
[ "${1:-}" = flash ] && [ -f "${2:-}" ] || { echo "usage: $0 flash <boot.img>"; exit 2; }
IMG=$2
state=$(adb get-state 2>/dev/null || true)
[ "$state" = recovery ] || { echo "No device in TWRP (adb state: '${state:-none}'). Boot TWRP: Vol Up+Home+Power."; exit 1; }
dev=$(adb shell getprop ro.product.device | tr -d '\r')
[ "$dev" = klte ] || { echo "Device is '$dev', not klte; refusing."; exit 1; }
size=$(stat -c%s "$IMG")
part=$(adb shell "blockdev --getsize64 $BOOT" | tr -d '\r')
[ "$size" -le "$part" ] || { echo "Image ($size) larger than boot partition ($part)."; exit 1; }
adb push "$IMG" /tmp/boot-flash.img >/dev/null
adb shell "dd if=/tmp/boot-flash.img of=$BOOT bs=4096 2>/dev/null && sync"
want=$(sha256sum "$IMG" | cut -d' ' -f1)
got=$(adb shell "head -c $size $BOOT | sha256sum" | cut -d' ' -f1)
[ "$want" = "$got" ] && echo "Flashed and verified ($want). Reboot with: adb reboot" || { echo "VERIFY FAILED"; exit 1; }
