# Samsung S3C6410 board (smdk6410_cruz), booted by U-Boot as a uImage.
# Work in progress: still links the virt object set.

ifeq ($(FULL),1)
  FULL_CFLAGS := -DBOARD_SMDK6410_CRUZ_FULL=1
endif

ARM_HEADERS = $(ARM_COMMON_HEADERS)
ARM_OBJS = $(ARM_STD_OBJS)

$(ARM_BUILD)/boot.o: $(ARM_BOARD_SRC)/boot.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(call arm-objs,uart s3c_vic s3c_timer s3c_irq): $(ARM_BUILD)/%.o: $(ARM_BOARD_SRC)/%.c $(ARM_BOARD_SRC)/%.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/s3c_lcd.o: $(ARM_BOARD_SRC)/s3c_lcd.c $(ARM_BOARD_SRC)/s3c_lcd.h $(ARM_HEADERS) src/system/graphics/fonts/font_8x8.h | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/s3c_touch.o: $(ARM_BOARD_SRC)/s3c_touch.c $(ARM_BOARD_SRC)/s3c_touch.h $(ARM_BOARD_SRC)/s3c_lcd.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/rootfs.o: $(ARM_BOARD_SRC)/rootfs.S build/arm-iphone3g-full/root.img | $(ARM_BUILD)
	$(call arm-cc)

arm-kernel: $(ARM_KERNEL) $(ARM_BUILD)/kernel-smdk6410_cruz.bin $(ARM_BUILD)/kernel-smdk6410_cruz.uimg

$(ARM_BUILD)/kernel-smdk6410_cruz.bin: $(ARM_KERNEL)
	$(ARM_OBJCOPY) -O binary $< $@

$(ARM_BUILD)/kernel-smdk6410_cruz.uimg: $(ARM_BUILD)/kernel-smdk6410_cruz.bin tools/mkuimage.py
	$(PYTHON) tools/mkuimage.py $< $@ --load 0x50008000 --entry 0x50008000 --name "NixelOS smdk6410_cruz"
