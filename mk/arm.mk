# ARM build: shared kernel rules plus the *_arm.bin user apps.
# Included from the top-level Makefile.
#
# The user apps are always available (os.img and `make packages` bundle them
# on x86 too). The kernel part is only loaded for ARCH=arm and pulls in
# mk/boards/$(BOARD).mk for the board-specific objects and rules.

ARM_CC ?= arm-none-eabi-gcc
QEMU_ARM ?= qemu-system-arm
FULL ?= 0
ARM_UI_TOUCH ?= 0
ARM_DISPLAY_WIDTH ?= 1280
ARM_DISPLAY_HEIGHT ?= 800

ARM_TOOL_PREFIX := $(patsubst %gcc,%,$(patsubst %gcc.exe,%,$(ARM_CC)))
ifeq ($(suffix $(ARM_CC)),.exe)
  ARM_OBJCOPY ?= $(ARM_TOOL_PREFIX)objcopy.exe
else
  ARM_OBJCOPY ?= $(ARM_TOOL_PREFIX)objcopy
endif

ARM_ARCH_DIR := src/kernel/arch/arm
ARM_GEN_SRC := src/kernel

# Defaults; a board file may override any of these.
ARM_CPU_FLAGS := -mcpu=cortex-a15
ARM_BUILD := build/arm
ARM_BOARD_SRC := src/kernel/board/$(BOARD)
ARM_VECTORS_SRC := $(ARM_ARCH_DIR)/vectors.S
ARM_BOARD_OWN_GIC :=
FULL_CFLAGS :=

# Recursive on purpose: evaluated after the board file sets ARM_BUILD.
ARM_KERNEL = $(ARM_BUILD)/kernel-$(BOARD).elf
ARM_LDSCRIPT = $(ARM_ARCH_DIR)/kernel-$(BOARD).ld
arm-objs = $(addprefix $(ARM_BUILD)/,$(addsuffix .o,$(1)))
ARM_MKDIR = $(PYTHON) -c "from pathlib import Path; Path('$(1)').mkdir(parents=True, exist_ok=True)"

# $(call arm-cc[,<extra flags>]) compiles $< to $@ and records header deps.
arm-cc = $(ARM_CC) $(ARM_CFLAGS) $(1) -MMD -MP -c $< -o $@
ARM_KFLAGS := -DNIXEL_KERNEL=1
ARM_WOLF_CFLAGS := -U__unix__ -U__linux__ -DWOLFSSL_USER_SETTINGS \
  -I$(ARM_GEN_SRC)/net/wireless/security -Isrc/system/libraries/tls/compat \
  -Isrc/system/libraries/tls/vendor/wolfssl -fno-stack-protector

ifeq ($(ARCH),arm)
# ==========================================================================
# Kernel
# ==========================================================================

# Header set for the virt-style boards; boards with other hardware set their own.
ARM_COMMON_HEADERS = $(ARM_ARCH_DIR)/mmu.h $(ARM_ARCH_DIR)/gic.h $(ARM_ARCH_DIR)/timer.h \
  $(ARM_ARCH_DIR)/arch_context.h $(ARM_GEN_SRC)/task.h $(ARM_GEN_SRC)/scheduler.h \
  $(ARM_GEN_SRC)/sched_policy.h $(ARM_GEN_SRC)/sched_wide.h \
  $(ARM_GEN_SRC)/arch/arch.h $(ARM_BOARD_SRC)/serial.h

# Machine-independent kernel, window manager and services.
ARM_CORE_SRC := \
  src/kernel/main.c src/kernel/startup_trace.c src/kernel/syscall.c \
  src/kernel/login.c src/kernel/bootlog.c \
  src/system/init/main.c \
  src/kernel/net/ipv4.c src/kernel/net/etherframe.c src/kernel/net/arp.c \
  src/kernel/net/udp.c src/kernel/net/icmp.c src/kernel/net/tcp.c \
  src/kernel/net/ntp.c src/kernel/net/dhcp.c src/kernel/net/dns.c \
  src/system/shell/commands.c src/system/shell/network_commands.c \
  src/system/shell/wifi_commands.c \
  src/system/shell/service_commands.c \
  src/system/graphics/wm/wm.c src/system/graphics/wm/presentation.c \
  src/system/graphics/wm/cursor.c src/system/graphics/wm/desktop.c \
  src/system/graphics/wm/touchui.c \
  src/system/graphics/wm/touchkbd.c \
  src/system/graphics/wm/screensaver.c \
  src/system/graphics/wm/desktop_wallpaper.c src/system/graphics/wm/start.c \
  src/system/graphics/widgets.c src/system/graphics/text_layout.c \
  src/system/graphics/session.c src/system/graphics/settings/settings.c \
  src/system/i18n/i18n.c \
  src/system/graphics/terminal/terminal.c src/system/graphics/screenshot/screenshot.c \
  src/system/graphics/image/png.c src/system/graphics/fonts/univers85ebo_16.c \
  src/system/graphics/dialog/dialog.c src/system/graphics/dialog/shutdown.c \
  src/system/graphics/dialog/crash_dialog.c \
  src/system/init/splash/startscreen.c src/system/init/splash/logo_data.c \
  src/system/services/input/input.c src/system/loader/app_loader.c \
  src/system/services/servicemgr/servicemgr.c \
  src/kernel/drivers/display/font.c src/kernel/keyboard.c src/kernel/clipboard.c src/kernel/file_open.c \
  src/kernel/hal/audio.c $(if $(filter 1,$(FULL)),,src/kernel/drivers/es1370.c) \
  src/system/services/audio/mixer.c src/system/services/audio/system_sound.c \
  src/apps/viewer/viewer.c

# Object list shared by the virt-style boards (virt, goyave, smdk6410_cruz, klte).
# Recursive so it can be named before ARM_CORE_OBJS/ARM_WOLF_OBJ are final.
ARM_STD_OBJS = \
  $(call arm-objs,start vectors task_switch boot mmu gic timer irq arch_cpu usermode \
    task scheduler sched_policy sched_wide memory mutex fs paging video display users hw_stubs) \
  $(ARM_CORE_OBJS) $(ARM_WOLF_OBJ) \
  $(call arm-objs,rtc virtio_rng net virtio_net serial virtio_gpu virtio_input input_bridge \
    virtio_blk fbcon shell font_8x8 debug fs_stubs virt_pci)

.PHONY: arm-kernel run-arm run-arm-gui

include mk/boards/$(BOARD).mk

ARM_CFLAGS := $(ARM_CPU_FLAGS) -marm -mfloat-abi=soft -O2 -g \
              -DSTARTUP_TRACE=0 -ffreestanding -fno-pie -fno-common -fno-builtin \
              -Wall -Wextra -nostdlib -Wa,--noexecstack $(FULL_CFLAGS) \
              -I$(ARM_BOARD_SRC) -I$(ARM_ARCH_DIR) -I$(ARM_GEN_SRC) -Isrc/system/graphics/fonts -DNIXEL_ARM=1 \
              -DNIXEL_DISPLAY_WIDTH=$(ARM_DISPLAY_WIDTH) -DNIXEL_DISPLAY_HEIGHT=$(ARM_DISPLAY_HEIGHT)
ifeq ($(ARM_UI_TOUCH),1)
  ARM_CFLAGS += -DNIXEL_TOUCH_UI=1 -DNIXEL_TOUCH_NO_TASKBAR=1
endif

ARM_CORE_OBJS := $(patsubst src/%.c,$(ARM_BUILD)/obj/%.o,$(ARM_CORE_SRC))
ARM_WOLF_OBJ := $(addprefix $(ARM_BUILD)/wolf/,$(addsuffix .o,sha sha256 hmac hash pwdbased aes))

$(ARM_KERNEL): $(ARM_OBJS) $(ARM_LDSCRIPT) Makefile mk/arm.mk mk/boards/$(BOARD).mk
	$(ARM_CC) $(ARM_CFLAGS) -T $(ARM_LDSCRIPT) $(ARM_OBJS) -o $@ -Wl,--build-id=none -lgcc

$(ARM_BUILD):
	$(call ARM_MKDIR,$@)

# --- Architecture (src/kernel/arch/arm) -------------------------------------
$(ARM_BUILD)/start.o: $(ARM_ARCH_DIR)/start.S | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/vectors.o: $(ARM_VECTORS_SRC) | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/task_switch.o: $(ARM_ARCH_DIR)/task_switch.S | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/mmu.o: $(ARM_ARCH_DIR)/mmu.c $(ARM_ARCH_DIR)/mmu.h | $(ARM_BUILD)
	$(call arm-cc)
ifeq ($(ARM_BOARD_OWN_GIC),)
$(call arm-objs,gic timer): $(ARM_BUILD)/%.o: $(ARM_ARCH_DIR)/%.c $(ARM_ARCH_DIR)/%.h | $(ARM_BUILD)
	$(call arm-cc)
endif
$(call arm-objs,irq arch_cpu): $(ARM_BUILD)/%.o: $(ARM_ARCH_DIR)/%.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/usermode.o: $(ARM_ARCH_DIR)/usermode.c $(ARM_ARCH_DIR)/usermode.h $(ARM_BOARD_SRC)/fbcon.h $(ARM_GEN_SRC)/task.h $(ARM_ARCH_DIR)/timer.h | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/paging.o: $(ARM_ARCH_DIR)/paging.c $(ARM_GEN_SRC)/mm.h $(ARM_GEN_SRC)/arch/arch.h | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))

# --- Generic kernel (src/kernel) ----------------------------------------------
$(call arm-objs,task scheduler sched_policy sched_wide): $(ARM_BUILD)/%.o: $(ARM_GEN_SRC)/%.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/memory.o: $(ARM_GEN_SRC)/memory.c $(ARM_GEN_SRC)/types.h | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/mutex.o: $(ARM_GEN_SRC)/mutex.c $(ARM_GEN_SRC)/mutex.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/fs.o: $(ARM_GEN_SRC)/fs.c $(ARM_GEN_SRC)/fs.h $(ARM_GEN_SRC)/users.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS) -DNIXEL_ARM=1)
$(ARM_BUILD)/display.o: $(ARM_GEN_SRC)/drivers/display.c $(ARM_GEN_SRC)/drivers/display.h $(ARM_GEN_SRC)/mm.h $(ARM_GEN_SRC)/hal/video.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/users.o: $(ARM_GEN_SRC)/users.c $(ARM_GEN_SRC)/users.h $(ARM_GEN_SRC)/fs.h $(ARM_GEN_SRC)/task.h $(ARM_GEN_SRC)/crypto/entropy.h | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS) -DNIXEL_ARM=1 $(ARM_WOLF_CFLAGS))
$(ARM_BUILD)/wolf/%.o: src/system/libraries/tls/vendor/wolfssl/wolfcrypt/src/%.c | $(ARM_BUILD)
	$(call ARM_MKDIR,$(@D))
	$(call arm-cc,$(ARM_KFLAGS) -DNIXEL_ARM=1 $(ARM_WOLF_CFLAGS))
$(ARM_BUILD)/obj/%.o: src/%.c | $(ARM_BUILD)
	$(call ARM_MKDIR,$(@D))
	$(call arm-cc,$(ARM_KFLAGS) -DNIXEL_ARM=1)
$(ARM_BUILD)/font_8x8.o: src/system/graphics/fonts/font_8x8.c src/system/graphics/fonts/font_8x8.h | $(ARM_BUILD)
	$(call arm-cc)

# --- Board glue (src/kernel/board/<board>), shared by the virt-style boards ----
$(call arm-objs,serial virtio_input virtio_blk virt_pci): $(ARM_BUILD)/%.o: $(ARM_BOARD_SRC)/%.c $(ARM_BOARD_SRC)/%.h | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/virtio_gpu.o: $(ARM_BOARD_SRC)/virtio_gpu.c $(ARM_BOARD_SRC)/virtio_gpu.h $(ARM_BOARD_SRC)/serial.h | $(ARM_BUILD)
	$(call arm-cc)
$(ARM_BUILD)/fbcon.o: $(ARM_BOARD_SRC)/fbcon.c $(ARM_BOARD_SRC)/fbcon.h $(ARM_BOARD_SRC)/virtio_gpu.h src/system/graphics/fonts/font_8x8.h | $(ARM_BUILD)
	$(call arm-cc)
$(call arm-objs,virtio_rng virtio_net s5l_touch): $(ARM_BUILD)/%.o: $(ARM_BOARD_SRC)/%.c $(ARM_BOARD_SRC)/%.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(call arm-objs,hw_stubs): $(ARM_BUILD)/%.o: $(ARM_BOARD_SRC)/%.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/irq_full.o: $(ARM_BOARD_SRC)/irq.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/debug.o: $(ARM_BOARD_SRC)/debug.c $(ARM_BOARD_SRC)/serial.h $(ARM_GEN_SRC)/drivers/serial.h | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/fs_stubs.o: $(ARM_BOARD_SRC)/fs_stubs.c $(ARM_GEN_SRC)/users.h $(ARM_GEN_SRC)/emergency.h | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/video.o: $(ARM_BOARD_SRC)/video.c $(ARM_BOARD_SRC)/virtio_gpu.h $(ARM_GEN_SRC)/hal/video.h | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/rtc.o: $(ARM_BOARD_SRC)/rtc.c $(ARM_GEN_SRC)/drivers/rtc.h | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/net.o: $(ARM_BOARD_SRC)/net.c $(ARM_BOARD_SRC)/virtio_net.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/input_bridge.o: $(ARM_BOARD_SRC)/input_bridge.c $(ARM_BOARD_SRC)/virtio_input.h $(ARM_GEN_SRC)/drivers/ps2.h | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))
$(ARM_BUILD)/shell.o: $(ARM_BOARD_SRC)/shell.c $(ARM_BOARD_SRC)/shell.h $(ARM_BOARD_SRC)/fbcon.h $(ARM_BOARD_SRC)/virtio_input.h $(ARM_GEN_SRC)/task.h $(ARM_ARCH_DIR)/timer.h | $(ARM_BUILD)
	$(call arm-cc,$(ARM_KFLAGS))

# --- Extra dependencies ------------------------------------------------------
# Generated headers must exist before the first compile; -MMD covers the rest.
$(ARM_BUILD)/obj/system/shell/commands.o $(ARM_BUILD)/obj/system/graphics/wm/start.o: src/include/os_version.h
$(ARM_BUILD)/obj/system/i18n/i18n.o: src/include/locale_data.h src/include/i18n_ids.h
$(ARM_BUILD)/obj/kernel/hal/audio.o $(ARM_BUILD)/obj/kernel/syscall.o \
  $(ARM_BUILD)/obj/system/services/audio/system_sound.o: .audio-debug-config
$(ARM_BUILD)/obj/kernel/hal/audio.o $(ARM_BUILD)/obj/kernel/drivers/es1370.o: \
  src/kernel/hal/audio.h src/kernel/drivers/es1370.h $(ARM_BOARD_SRC)/virt_pci.h
$(filter $(ARM_BUILD)/obj/system/graphics/wm/%,$(ARM_CORE_OBJS)): src/kernel/types.h \
  src/system/graphics/wm/wm.h src/system/graphics/wm/touchui.h src/system/graphics/wm/touchkbd.h

-include $(ARM_OBJS:.o=.d)

# --- QEMU (virt) ---------------------------------------------------------------
QEMU_ARM_FLAGS = -M virt,highmem=off -cpu cortex-a15 -m 256M \
  -global virtio-mmio.force-legacy=false -device virtio-gpu-device \
  -device virtio-keyboard-device -device virtio-tablet-device \
  -device virtio-rng-device $(QEMU_ARM_AUDIO_FLAGS) \
  -netdev user,id=net0 -device virtio-net-device,netdev=net0 \
  -drive file=os.img,format=raw,if=none,id=vblk \
  -device virtio-blk-device,drive=vblk

run-arm: $(ARM_BUILD)/kernel-virt.elf
	$(QEMU_ARM) $(QEMU_ARM_FLAGS) -display none -monitor none -serial stdio -kernel $<

run-arm-gui: $(ARM_BUILD)/kernel-virt.elf
	$(QEMU_ARM) $(QEMU_ARM_FLAGS) -display sdl -name NixelOS-ARM -kernel $< \
		-serial file:$(ARM_BUILD)/run-serial.log

else
# Not building for ARM: point people at the right invocation.
.PHONY: arm-kernel run-arm run-arm-gui
arm-kernel run-arm run-arm-gui:
	@echo "'$@' needs ARCH=arm, e.g.: make ARCH=arm $@" >&2; exit 1
endif

# ==========================================================================
# User apps (*_arm.bin)
# ==========================================================================
ARM_APP_NAMES := sound userhello memtest crashtest files calc notepad mines hexview taskmgr sysdiag chess oobe setwall ping netdiag http_test curl irc telnetd tunnel lspci demo3d crash_debug shutdown reboot ncc pkg
ARM_APP_BINS := $(addsuffix _arm.bin,$(ARM_APP_NAMES))
ARM_APP_DIR := $(ARM_BUILD)/app
ARM_APP_CFLAGS := $(ARM_CPU_FLAGS) -marm -mfloat-abi=soft -O2 -ffreestanding \
  -fno-pie -fno-builtin -nostdlib -Isrc/kernel -Isrc/system/user -Isrc/system/graphics/fonts
arm-app-cc = $(ARM_CC) $(ARM_APP_CFLAGS) $(1) -MMD -MP -c $< -o $@

.PHONY: arm-apps clean-arm
arm-apps: $(ARM_APP_BINS)

$(ARM_APP_DIR):
	$(call ARM_MKDIR,$@)

$(ARM_APP_DIR)/crt0.o: src/system/user/crt0_arm.S | $(ARM_APP_DIR)
	$(call arm-app-cc)
$(ARM_APP_DIR)/runtime.o: src/system/user/runtime.c | $(ARM_APP_DIR)
	$(call arm-app-cc)
$(ARM_APP_DIR)/%.o: src/apps/%/main.c src/system/user/sys_api.h src/system/user/arch_syscall.h | $(ARM_APP_DIR)
	$(call arm-app-cc)

# Extra objects for multi-file apps.
$(ARM_APP_DIR)/pkg.o: ARM_APP_CFLAGS += -DPKG_REPO_HOST='"$(PKG_REPO)"' -DPKG_REPO_BASE='"$(PKG_REPO_BASE)"'

$(ARM_APP_DIR)/chess_engine.o: src/apps/chess/engine.c | $(ARM_APP_DIR)
	$(call arm-app-cc)
chess_arm.bin: $(ARM_APP_DIR)/chess_engine.o

$(ARM_APP_DIR)/mp3.o: src/apps/sound/mp3.c src/apps/sound/mp3.h src/apps/sound/upstream/minimp3.h src/apps/sound/compat/string.h src/apps/sound/compat/stdlib.h | $(ARM_APP_DIR)
	$(call arm-app-cc,-Isrc/apps/sound/compat)
$(ARM_APP_DIR)/sound.o: src/apps/sound/mp3.h
# Match types.h: newlib's stdint.h would otherwise make 32-bit types long.
$(ARM_APP_DIR)/sound.o $(ARM_APP_DIR)/mp3.o: ARM_APP_CFLAGS += -U__INT32_TYPE__ -D__INT32_TYPE__=int \
  -U__UINT32_TYPE__ "-D__UINT32_TYPE__=unsigned int"
sound_arm.bin: $(ARM_APP_DIR)/mp3.o

$(ARM_APP_DIR)/ncc_%.o: src/sdk/%.c | $(ARM_APP_DIR)
	$(call arm-app-cc)
ncc_arm.bin: $(ARM_APP_DIR)/ncc_compiler.o $(ARM_APP_DIR)/ncc_design.o $(ARM_APP_DIR)/ncc_project.o

$(ARM_APP_BINS): %_arm.bin: $(ARM_APP_DIR)/crt0.o $(ARM_APP_DIR)/%.o $(ARM_APP_DIR)/runtime.o src/system/user/app_arm.ld
	$(ARM_CC) $(ARM_APP_CFLAGS) -T src/system/user/app_arm.ld -e _start $(filter %.o,$^) -o $(ARM_APP_DIR)/$*_arm.elf -lgcc
	$(ARM_OBJCOPY) -O binary $(ARM_APP_DIR)/$*_arm.elf $@

-include $(wildcard $(ARM_APP_DIR)/*.d)

clean-arm:
	$(PYTHON) -c "import shutil; from pathlib import Path; p=Path('$(ARM_BUILD)'); shutil.rmtree(p) if p.exists() else None"
