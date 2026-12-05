# QEMU "virt" machine: Cortex-A15, GICv2, virtio-mmio devices. Default ARM board.
# ARM_UI_TOUCH=1 builds a phone-sized touch UI into build/arm-touch.

ifeq ($(ARM_UI_TOUCH),1)
  ARM_BUILD := build/arm-touch
  ARM_DISPLAY_WIDTH := 320
  ARM_DISPLAY_HEIGHT := 480
endif

ARM_HEADERS = $(ARM_COMMON_HEADERS)
ARM_OBJS = $(ARM_STD_OBJS)

$(ARM_BUILD)/boot.o: $(ARM_ARCH_DIR)/boot.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))

arm-kernel: $(ARM_KERNEL)
