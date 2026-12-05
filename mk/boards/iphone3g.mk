# iPhone 3G (Samsung S5L8900, ARM1176JZF-S).
#   FULL=0  minimal bring-up kernel (src/kernel/board/iphone3g)
#   FULL=1  full NixelOS kernel     (src/kernel/board/iphone3g-full)

ARM_CPU_FLAGS := -mcpu=arm1176jzf-s

ifeq ($(FULL),1)
  ARM_BUILD := build/arm-iphone3g-full
  ARM_BOARD_SRC := src/kernel/board/iphone3g-full
  FULL_CFLAGS := -DBOARD_IPHONE3G=1
  ARM_HEADERS := $(ARM_ARCH_DIR)/mmu.h $(ARM_ARCH_DIR)/arch_context.h \
                 $(ARM_GEN_SRC)/task.h $(ARM_GEN_SRC)/scheduler.h \
                 $(ARM_GEN_SRC)/sched_policy.h $(ARM_GEN_SRC)/sched_wide.h \
                 $(ARM_GEN_SRC)/arch/arch.h $(ARM_BOARD_SRC)/serial.h \
                 $(ARM_BOARD_SRC)/uart.h $(ARM_BOARD_SRC)/s5l_vic.h \
                 $(ARM_BOARD_SRC)/s5l_timer.h $(ARM_BOARD_SRC)/s5l_lcd.h \
                 $(ARM_BOARD_SRC)/s5l_power.h
  ARM_OBJS = \
    $(call arm-objs,start vectors task_switch boot mmu arch_cpu usermode \
      task scheduler sched_policy sched_wide memory mutex fs paging video display users hw_stubs) \
    $(ARM_CORE_OBJS) $(ARM_WOLF_OBJ) \
    $(call arm-objs,rtc net virtio_net virtio_rng serial virtio_gpu virtio_input \
      input_bridge virtio_blk s5l_touch fbcon font_8x8 debug fs_stubs virt_pci \
      irq_full uart s5l_vic s5l_timer s5l_lcd s5l_ramdisk s5l_power s5l_i2c s5l_battery \
      s5l_sdio wifi_fw)
else
  ARM_BUILD := build/arm-iphone3g
  ARM_BOARD_SRC := src/kernel/board/iphone3g
  ARM_HEADERS := $(ARM_GEN_SRC)/types.h $(ARM_GEN_SRC)/arch/arch.h \
                 $(ARM_BOARD_SRC)/uart.h $(ARM_BOARD_SRC)/s5l_vic.h \
                 $(ARM_BOARD_SRC)/s5l_timer.h $(ARM_BOARD_SRC)/s5l_irq.h \
                 $(ARM_BOARD_SRC)/s5l_lcd.h $(ARM_BOARD_SRC)/s5l_ramdisk.h \
                 $(ARM_BOARD_SRC)/s5l_power.h
  ARM_OBJS = $(call arm-objs,start vectors boot uart s5l_vic s5l_timer s5l_irq \
    s5l_lcd s5l_ramdisk s5l_power font_8x8 memory)
endif

ARM_VECTORS_SRC := $(ARM_BOARD_SRC)/vectors.S

$(ARM_BUILD)/boot.o: $(ARM_BOARD_SRC)/boot.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/uart.o: $(ARM_BOARD_SRC)/uart.c $(ARM_BOARD_SRC)/uart.h | $(ARM_BUILD)
	$(call arm-cc)
$(call arm-objs,s5l_vic s5l_timer s5l_irq s5l_lcd s5l_ramdisk s5l_power s5l_i2c s5l_sdio): \
  $(ARM_BUILD)/%.o: $(ARM_BOARD_SRC)/%.c $(ARM_BOARD_SRC)/%.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/s5l_battery.o: $(ARM_BOARD_SRC)/s5l_battery.c $(ARM_BOARD_SRC)/s5l_battery.h $(ARM_BOARD_SRC)/s5l_i2c.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/wifi_fw.o: $(ARM_BOARD_SRC)/wifi_fw.S firmware/sd8686.ucode firmware/sd8686_helper.ucode | $(ARM_BUILD)
	$(call arm-cc)

arm-kernel: $(ARM_KERNEL) $(ARM_BUILD)/kernel-iphone3g.bin

$(ARM_BUILD)/kernel-iphone3g.bin: $(ARM_KERNEL)
	$(ARM_OBJCOPY) -O binary $< $@
