# iPhone 3G (S5L8900) board notes

Minimal OpenIBoot payload for the iPhone 3G. Loaded at `0x09000000` with
`oibc` (`!kernel-iphone3g.bin`, then `go 0x09000000`), below OpenIBoot's heap
at `0x0A000000`.

## Serial

UART0 at `0x3CC00000`, 115200 8N1, 24 MHz `EXT_UCLK0`. Clock gate is
`0x3C50004C` bit 9. TX is polled.

## Interrupts

- VIC0: `0x38E00000` (PL192). VIC1 is at `0x38E01000`.
- VICADDRESS (`+0xF00`) returns the active source and writing it is EOI.
- Timer is VIC line 7, routed as IRQ (`VICINTSELECT = 0`).

`s5l_vic.c` programs the controller in non-vectored mode: `VICVECTADDRS[i] = i`,
then reads the source number from VICADDRESS.

## Timer

Timer block at `0x3E200000`; timer 4 is the 32-bit channel at `+0xA0`
(`CONFIG 0x00`, `STATE 0x04`, `DATA0 0x08`, `DATA1 0x0C`, `PRESCALER 0x10`).
Clock gate is `0x3C50004C` bit 5.

The timer runs at 12 MHz (24 MHz source / 2) with config `0x1450`:

- PWM/match0 mode
- 24 MHz clock select
- /1 divider
- match0 interrupt enable

A 100 Hz tick uses a 120000-tick match window. PWM mode does not reload at
DATA0, so the handler resets the counter (`STATE = start | update`) after
acknowledging the latch. Interrupt ack is write-1-to-clear at `+0xF4`; the
status alias is at `+0x10000`.

`boot.c` prints the VIC ID, enables the timer line, then prints one `.` per
tick and a `tick 0x...` line every 100 ticks.

## LCD

OpenIBoot leaves window 2 active with its framebuffer at `0x0FD00000`
(320x480, RGB565, 640 bytes/line). `s5l_lcd.c` reads the base, size and stride
back from the window registers instead of hardcoding them, then falls back to
the OpenIBoot defaults if the registers look invalid.

The kernel does not reconfigure the LCD controller; it only draws into the
existing framebuffer. MMU and caches are off after `start.S`, so stores go
straight to physical memory. `boot.c` draws color bars, a NixelOS splash, and
a live tick counter with a blinking status square (updated every 50 ticks).

Verified on hardware (2026-11-28): the splash renders and the tick counter
advances, so both the LCD framebuffer path and the VIC/timer IRQ path work.

## RAM disk

`tools/iphone3g/mkramdisk.py` writes a 64-byte-header blob (magic `NRAM`,
version, type, dimensions, length, byte-sum checksum, name). Load it with
`oibc` at `0x09200000`, above the kernel and below OpenIBoot's heap:

```
python3 tools/iphone3g/mkramdisk.py build/arm-iphone3g/ramdisk.img
tools/iphone3g/load.py build/arm-iphone3g/kernel-iphone3g.bin \
    --blob build/arm-iphone3g/ramdisk.img
```

NixelOS validates the header and checksum, then shows the name, length,
checksum and the text payload on the LCD. Image payloads are reserved for a
later stage.

Verified on hardware (2026-11-28): the loaded blob's `hello.txt` header and
payload render on the LCD, so the oibc RAM-disk path works.

## Build

```
make ARCH=arm BOARD=iphone3g arm-kernel
```

Outputs `build/arm-iphone3g/kernel-iphone3g.elf` and
`build/arm-iphone3g/kernel-iphone3g.bin`.
