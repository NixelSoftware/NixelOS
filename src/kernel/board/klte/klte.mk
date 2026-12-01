# NixelOS SM-G900F (klte) payload build. Included from the top Makefile when
# BOARD=klte. Standalone for now; the full kernel link comes later.
KLTE_SRC   := src/kernel/board/klte
# KLTE_MMU: 0=MMU off, 1=NC framebuffer, 2=strongly-ordered framebuffer
KLTE_MMU   ?= 1
# KLTE_STOP: park after this stage number (debug bisect); 99 = never
KLTE_STOP  ?= 99
KLTE_BUILD := build/klte-m$(KLTE_MMU)-s$(KLTE_STOP)
KLTE_STOCK ?= firmware/klte/boot.img
KLTE_CC    ?= $(ARM_CC)
KLTE_CFLAGS := -mcpu=cortex-a15 -marm -ffreestanding -nostdlib -O2 -Wall -Wextra -DKLTE_MMU=$(KLTE_MMU) -DKLTE_STOP=$(KLTE_STOP) -I$(KLTE_SRC)
KLTE_OBJS  := $(KLTE_BUILD)/start.o $(KLTE_BUILD)/main.o $(KLTE_BUILD)/font.o

$(KLTE_BUILD):
	$(PYTHON) -c "from pathlib import Path; Path('$@').mkdir(parents=True, exist_ok=True)"

$(KLTE_BUILD)/start.o: $(KLTE_SRC)/start.S | $(KLTE_BUILD)
	$(KLTE_CC) $(KLTE_CFLAGS) -c $< -o $@
$(KLTE_BUILD)/main.o: $(KLTE_SRC)/main.c $(KLTE_SRC)/font.h | $(KLTE_BUILD)
	$(KLTE_CC) $(KLTE_CFLAGS) -c $< -o $@
$(KLTE_BUILD)/font.o: $(KLTE_SRC)/font_8x8.c $(KLTE_SRC)/font.h | $(KLTE_BUILD)
	$(KLTE_CC) $(KLTE_CFLAGS) -c $< -o $@

$(KLTE_BUILD)/klte.elf: $(KLTE_OBJS) $(KLTE_SRC)/klte.ld
	$(KLTE_CC) $(KLTE_CFLAGS) -T $(KLTE_SRC)/klte.ld -Wl,--build-id=none $(KLTE_OBJS) -o $@

$(KLTE_BUILD)/klte.bin: $(KLTE_BUILD)/klte.elf
	$(ARM_OBJCOPY) -O binary $< $@

# Android boot image: stock header/ramdisk/QCDT with our kernel slot.
$(KLTE_BUILD)/boot-nixel.img: $(KLTE_BUILD)/klte.bin $(KLTE_STOCK) tools/klte_bootimg.py
	$(PYTHON) tools/klte_bootimg.py $(KLTE_STOCK) $< $@

.PHONY: klte-bootimg klte-flash klte-restore
klte-bootimg: $(KLTE_BUILD)/boot-nixel.img

klte-flash: $(KLTE_BUILD)/boot-nixel.img
	sh tools/klte_flash.sh flash $<

klte-restore:
	sh tools/klte_flash.sh flash $(KLTE_STOCK)
