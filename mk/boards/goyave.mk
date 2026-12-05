# goyave tablet board (1024x600 panel).
# Work in progress: still links the virt object set.

ARM_HEADERS = $(ARM_COMMON_HEADERS)
ARM_OBJS = $(ARM_STD_OBJS)
# The board has its own GIC and timer drivers.
ARM_BOARD_OWN_GIC := 1

$(ARM_BUILD)/head.o: $(ARM_BOARD_SRC)/head.S | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/boot.o: $(ARM_BOARD_SRC)/boot.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc)
$(call arm-objs,uart gic timer i2c adi): $(ARM_BUILD)/%.o: $(ARM_BOARD_SRC)/%.c $(ARM_BOARD_SRC)/%.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/goyave_display.o: $(ARM_BOARD_SRC)/display.c $(ARM_BOARD_SRC)/display.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/touch.o: $(ARM_BOARD_SRC)/touch.c $(ARM_BOARD_SRC)/touch.h $(ARM_BOARD_SRC)/i2c.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc)

.PHONY: goyave-bootimg
arm-kernel: $(ARM_KERNEL) $(ARM_BUILD)/kernel-goyave.bin

$(ARM_BUILD)/kernel-goyave.bin: $(ARM_KERNEL)
	$(ARM_OBJCOPY) -O binary $< $@

# Stock KERNEL.img with our kernel spliced in.
goyave-bootimg: $(ARM_BUILD)/kernel-goyave.bin
	$(PYTHON) tools/goyave_boot.py firmware/goyave/KERNEL.img $< $(ARM_BUILD)/KERNEL-nixel.img
