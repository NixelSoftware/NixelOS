.DEFAULT_GOAL := all

PYTHON ?= python3
NASM ?= nasm
CC ?= gcc
LD ?= ld
AR ?= ar
OBJCOPY ?= objcopy
QEMU ?= qemu-system-i386

UNAME_S := $(shell uname -s)

# Customizable QEMU settings
# NVMe alternative: -drive file=os.img,format=raw,if=none,id=nvm0 -device nvme,serial=NIXELNVME01,drive=nvm0
QEMU_DRIVE ?= -drive file=os.img,format=raw,index=0,media=disk
QEMU_ACCEL ?= auto
QEMU_NETCARD ?= e1000
QEMU_MEMORY ?= 512M
QEMU_CPU ?= max
QEMU_DHCP ?= 192.168.100.0/24,dhcpstart=192.168.100.227
QEMU_FORWARD ?= ,hostfwd=tcp::2423-:8080,hostfwd=tcp::2121-:21,hostfwd=tcp::20000-:20000,hostfwd=tcp::2323-:2323
QEMU_USB ?= -device piix3-usb-uhci,id=uhci -device usb-mouse,bus=uhci.0
ifeq ($(UNAME_S),Darwin)
QEMU_DISPLAY ?= sdl
QEMU_VGA ?= std
QEMU_AUDIO_DRIVER ?= coreaudio
else
QEMU_DISPLAY ?= sdl,gl=off
QEMU_VGA ?= virtio
QEMU_AUDIO_DRIVER ?= sdl
endif
QEMU_AUDIO_FLAGS = -audiodev $(QEMU_AUDIO_DRIVER),id=audio0 -machine pcspk-audiodev=audio0
QEMU_EXTRA ?=
QEMU_OPL ?= 1
ifeq ($(QEMU_OPL),1)
QEMU_OPL_FLAGS = -device adlib,audiodev=audio0
else
QEMU_OPL_FLAGS =
endif

NOGUI ?= 0
ENABLE_OOBE ?= 0
DEBUG_SUBSYSTEMS ?= 0
LOCALE ?= en
# Suppress audio HAL, driver, and audio syscall debug logs.
NO_AUDIO_DEBUG ?= 1
STARTUP_TRACE ?= 0
# 0=normal, 1=input-only runtime, 2=normal without audio, 3=idle runtime.
STARTUP_PROFILE ?= 0
BOOT_TIMEOUT ?= 3
BOOTARGS ?=

ifeq ($(OS),Windows_NT)
  ifeq ($(origin PYTHON),file)
    PYTHON := python
  endif
  ifeq ($(origin CC),default)
    CC := i686-elf-gcc
  endif
  ifeq ($(origin LD),default)
    LD := i686-elf-ld
  endif
  ifeq ($(origin AR),default)
    AR := i686-elf-ar
  endif
  ifeq ($(origin OBJCOPY),file)
    OBJCOPY := i686-elf-objcopy
  endif
endif

ifeq ($(UNAME_S),Darwin)
  ifeq ($(origin PYTHON),file)
    PYTHON := python3
  endif
  ifeq ($(origin CC),default)
    CC := i686-elf-gcc
  endif
  ifeq ($(origin LD),default)
    LD := i686-elf-ld
  endif
  ifeq ($(origin AR),default)
    AR := i686-elf-ar
  endif
  ifeq ($(origin OBJCOPY),file)
    OBJCOPY := i686-elf-objcopy
  endif
endif

ifeq ($(QEMU_ACCEL),auto)
  QEMU_KVM_AVAILABLE := $(shell $(PYTHON) -c "import os,platform; print(int(platform.system() == 'Linux' and platform.machine().lower() in ('x86_64', 'amd64', 'i386', 'i686') and os.access('/dev/kvm', os.R_OK | os.W_OK)))")
  ifeq ($(QEMU_KVM_AVAILABLE),1)
    QEMU_ACCEL_FLAGS := -accel kvm -accel tcg
  else
    QEMU_ACCEL_FLAGS := -accel tcg
  endif
else
  QEMU_ACCEL_FLAGS := -accel $(QEMU_ACCEL)
endif

NASM_FORMAT := elf32
LD_FORMAT := elf_i386
LDFLAGS := -m $(LD_FORMAT)

ifneq ($(filter-out 0 1,$(DEBUG_SUBSYSTEMS)),)
  $(error DEBUG_SUBSYSTEMS must be 0 or 1)
endif
ifneq ($(filter-out 0 1,$(NO_AUDIO_DEBUG)),)
  $(error NO_AUDIO_DEBUG must be 0 or 1)
endif
ifneq ($(filter-out 0 1,$(STARTUP_TRACE)),)
  $(error STARTUP_TRACE must be 0 or 1)
endif
ifneq ($(filter-out 0 1 2 3,$(STARTUP_PROFILE)),)
  $(error STARTUP_PROFILE must be 0, 1, 2 or 3)
endif
ifneq ($(filter-out 0 1,$(ENABLE_OOBE)),)
  $(error ENABLE_OOBE must be 0 or 1)
endif

ifneq ($(filter-out 0 1,$(NOGUI)),)
  $(error NOGUI must be 0 or 1)
endif

ifeq ($(ENABLE_OOBE),1)
  OOBE_VAL := -DENABLE_OOBE=1
else
  OOBE_VAL :=
endif

CFLAGS := -DSTARTUP_TRACE=$(STARTUP_TRACE) -DSTARTUP_PROFILE=$(STARTUP_PROFILE) \
          -O2 -m32 -ffreestanding -fno-leading-underscore -fno-pie \
          -mno-stack-arg-probe -mno-sse -mno-sse2 -mno-mmx \
          -DDEBUG_SUBSYSTEMS=$(DEBUG_SUBSYSTEMS) -DNO_AUDIO_DEBUG=$(NO_AUDIO_DEBUG) $(OOBE_VAL) -Isrc/include
NASMFLAGS := -f $(NASM_FORMAT) -DSTARTUP_TRACE=$(STARTUP_TRACE)

ARCH ?= i386
BOARD ?= pc
ARCH_DIR := src/kernel/arch/$(ARCH)
CFLAGS += -I$(ARCH_DIR)

ifeq ($(ARCH),i386)
  ARCH_C := $(ARCH_DIR)/idt.c $(ARCH_DIR)/irq.c $(ARCH_DIR)/paging.c \
            $(ARCH_DIR)/arch_i386.c $(ARCH_DIR)/arch_fpu.c $(ARCH_DIR)/timer.c
  ARCH_ASM := $(ARCH_DIR)/kernel_entry.asm $(ARCH_DIR)/idt_asm.asm \
              $(ARCH_DIR)/task_switch.asm $(ARCH_DIR)/gdt_asm.asm
else ifeq ($(ARCH),arm)
  ifeq ($(BOARD),pc)
    BOARD := virt
  endif
  ifeq ($(filter $(BOARD),virt iphone3g, smdk6410_cruz, goyave klte),)
    $(error BOARD=$(BOARD) is not supported for ARCH=arm; use BOARD=virt or BOARD=iphone3g)
  endif
else
  $(error ARCH=$(ARCH) is not implemented; only i386 and arm build today)
endif

KERNEL_CORE_C := \
  src/kernel/memory.c src/kernel/users.c src/kernel/startup_trace.c src/kernel/main.c \
  src/system/shell/commands.c src/system/shell/network_commands.c src/system/shell/wifi_commands.c \
  src/system/init/main.c \
  src/system/graphics/wm/wm.c src/system/graphics/wm/presentation.c \
  src/system/graphics/widgets.c src/system/graphics/text_layout.c \
  src/system/graphics/settings/settings.c src/system/graphics/session.c \
  src/system/graphics/installer/installer.c src/system/i18n/i18n.c \
  src/system/services/input/input.c src/system/services/audio/system_sound.c \
  src/system/services/audio/mixer.c src/system/loader/app_loader.c \
  src/kernel/syscall.c src/system/init/splash/startscreen.c \
  src/system/init/splash/logo_data.c src/system/graphics/screenshot/screenshot.c \
  src/system/graphics/image/png.c src/kernel/drivers/display.c src/kernel/hal/video.c \
  src/kernel/hal/wifi.c src/kernel/net/wireless/ieee80211.c \
  src/kernel/hal/net.c src/kernel/net/ipv4.c src/kernel/net/etherframe.c src/kernel/net/arp.c \
  src/kernel/net/tcp.c src/kernel/net/udp.c src/kernel/net/icmp.c \
  src/kernel/net/ntp.c src/kernel/net/dhcp.c src/kernel/net/dns.c src/kernel/fs.c \
  src/system/graphics/wm/cursor.c src/kernel/drivers/display/font.c \
  src/kernel/keyboard.c src/kernel/clipboard.c src/kernel/file_open.c src/system/graphics/fonts/univers85ebo_16.c \
  src/system/graphics/fonts/font_8x8.c \
  src/system/graphics/wm/desktop.c src/kernel/task.c src/kernel/scheduler.c \
  src/kernel/sched_policy.c src/kernel/sched_wide.c src/kernel/mutex.c \
  src/system/graphics/dialog/dialog.c src/system/graphics/dialog/shutdown.c \
  src/apps/viewer/viewer.c src/system/graphics/terminal/terminal.c \
  src/system/graphics/wm/screensaver.c \
  src/system/graphics/wm/desktop_wallpaper.c src/system/icons/network.h \
  src/kernel/hal/audio.c src/system/icons/sound.h src/system/graphics/wm/start.c \
  src/kernel/hal/usb.c src/kernel/drivers/usb/mass_storage.c \
  src/kernel/login.c src/kernel/emergency.c src/kernel/bootlog.c \
  src/system/graphics/dialog/crash_dialog.c

BOARD_C_PC := \
  src/kernel/drivers/display/vga.c src/kernel/drivers/display/intel_gma.c \
  src/kernel/drivers/display/i915/i915.c src/kernel/drivers/display/i915/gen4_engine.c \
  src/kernel/drivers/display/qemu.c src/kernel/drivers/display/virtio_gpu.c \
  src/kernel/drivers/display/virgl.c \
  src/kernel/drivers/pci.c src/kernel/drivers/delay.c src/kernel/net/phys/broadcom.c \
  src/kernel/drivers/ata.c src/kernel/net/amd/pcnet.c \
  src/kernel/net/intel/e1000.c src/kernel/net/broadcom/tg3.c src/kernel/net/broadcom/b44.c \
  src/kernel/net/realtek/r8169.c src/kernel/net/wireless/broadcom/b43/b43.c \
  src/kernel/net/wireless/broadcom/b43/b43_firmware.c \
  src/kernel/net/wireless/broadcom/b43/b43_boot.c \
  src/kernel/net/wireless/intel/iwlegacy/iwlegacy.c \
  src/kernel/net/wireless/intel/iwlegacy/3945.c \
  src/kernel/net/wireless/intel/iwlegacy/firmware.c \
  src/kernel/net/wireless/intel/iwlegacy/eeprom.c \
  src/kernel/net/wireless/intel/iwlegacy/bsm.c \
  src/kernel/net/wireless/intel/iwlegacy/rx.c \
  src/kernel/net/wireless/intel/iwlegacy/session.c \
  src/kernel/net/wireless/intel/iwlegacy/device.c \
  src/kernel/net/wireless/intel/iwlegacy/command.c \
  src/kernel/net/wireless/intel/iwlegacy/scan.c \
  src/kernel/net/wireless/intel/iwlegacy/power.c \
  src/kernel/net/wireless/intel/iwlegacy/tx.c \
  src/kernel/net/wireless/intel/iwlegacy/station.c \
  src/kernel/net/wireless/intel/iwlegacy/bss.c \
  src/kernel/net/wireless/intel/iwlegacy/rsn.c \
  src/kernel/net/wireless/intel/iwlegacy/pci_power.c \
  $(wildcard src/kernel/net/wireless/intel/iwlegacy/station/*.c) \
  src/kernel/drivers/serial.c src/kernel/drivers/floppy.c \
  src/kernel/drivers/sb16_driver.c src/kernel/drivers/hda.c src/kernel/drivers/pc_speaker.c \
  src/kernel/drivers/power.c src/kernel/drivers/acpi.c \
  src/kernel/drivers/ps2.c src/kernel/drivers/rtc.c \
  src/kernel/drivers/usb/uhci.c src/kernel/drivers/usb/ehci_handoff.c \
  src/kernel/drivers/usb/ehci.c \
  src/kernel/drivers/usb/uvc.c src/kernel/drivers/usb/uvc_proto.c \
  src/kernel/drivers/nvme.c src/kernel/drivers/ahci.c

ifeq ($(ARCH),i386)
  ifeq ($(BOARD),pc)
    BOARD_C := $(BOARD_C_PC)
    LDSCRIPT := $(ARCH_DIR)/kernel-pc.ld
  else
    $(error BOARD=$(BOARD) is not implemented; only pc builds today)
  endif
endif

KERNEL_C := $(KERNEL_CORE_C) $(BOARD_C) $(ARCH_C)
KERNEL_ASM := $(ARCH_ASM)
KERNEL_OBJ := $(KERNEL_ASM:.asm=.o) $(KERNEL_C:.c=.o)
KERNEL_HEADERS := src/kernel/startup_trace.h src/kernel/task.h src/kernel/scheduler.h \
                  src/kernel/mutex.h src/kernel/sched_policy.h src/kernel/sched_wide.h \
                  src/kernel/mm.h src/kernel/arch/arch.h $(ARCH_DIR)/arch_fpu.h \
                  $(ARCH_DIR)/paging.h $(ARCH_DIR)/idt.h $(ARCH_DIR)/irq.h
$(KERNEL_C:.c=.o): CFLAGS += -DNIXEL_KERNEL=1 -Isrc/kernel
$(KERNEL_OBJ): $(KERNEL_HEADERS)

.PHONY: FORCE_AUDIO_DEBUG_CONFIG
.audio-debug-config: FORCE_AUDIO_DEBUG_CONFIG
	$(PYTHON) -c "from pathlib import Path; p=Path('$@'); value='$(NO_AUDIO_DEBUG)\n'; p.write_text(value) if not p.exists() or p.read_text() != value else None"

src/kernel/hal/audio.o src/kernel/drivers/hda.o src/kernel/drivers/sb16_driver.o src/kernel/syscall.o src/system/services/audio/system_sound.o: .audio-debug-config src/kernel/drivers/serial.h

STANDARD_APPS := files mines calc notepad floppy_debug ping netdiag http_test curl \
                 crash_debug shutdown userhello sound oobe sysdiag reboot setwall \
                 lspci demo3d irc telnetd taskmgr tunnel ncc designer camera pkg panictest
PACKAGE_APPS := chess hexview
APPS := $(STANDARD_APPS) syndig qksrv qkftp glcube glscene
APP_BINS := $(addsuffix .bin,$(APPS)) browser.bin mail.bin sdkhost.bin
# Compiler support routines (memcpy/memset/memmove/memcmp) for freestanding apps.
APP_RUNTIME := src/system/user/runtime.o
APP_CRT0 := src/system/user/crt0.o

.PHONY: all run clean clean-build FORCE_VERSION test-virgl

test-virgl:
	sh src/kernel/drivers/display/tests/run_virgl_tests.sh

src/include/os_version.h: FORCE_VERSION VERSION tools/generate_version.py
	$(PYTHON) tools/generate_version.py

.PHONY: FORCE_LOCALE
FORCE_LOCALE:
LOCALE_FILES := resources/locale/en.lang $(wildcard resources/locale/$(LOCALE).lang)
src/include/locale_data.h src/include/i18n_ids.h: FORCE_LOCALE tools/build_locale.py $(LOCALE_FILES)
	$(PYTHON) tools/build_locale.py --locale $(LOCALE) --output src/include/locale_data.h --ids-output src/include/i18n_ids.h
src/system/i18n/i18n.o: src/include/locale_data.h src/include/i18n_ids.h
src/system/graphics/installer/installer.o: src/include/i18n_ids.h

src/system/shell/commands.o src/system/graphics/wm/start.o: src/include/os_version.h
ifeq ($(ARCH),arm)
all: arm-kernel
else
all: os.img
endif

%.o: %.c Makefile
	$(CC) $(CFLAGS) -c $< -o $@

%.o: %.asm Makefile
	$(NASM) $(NASMFLAGS) $< -o $@

$(STANDARD_APPS:%=%.bin) $(PACKAGE_APPS:%=%.bin): %.bin: Makefile $(APP_CRT0) src/apps/%/main.o $(APP_RUNTIME)
	$(LD) $(LDFLAGS) -Ttext 0xC00000 -e _start $(filter %.o,$^) -o src/apps/$*/$*.tmp
	$(OBJCOPY) -O binary --remove-section=.bss --remove-section=.reloc src/apps/$*/$*.tmp $@
	$(PYTHON) -c "from pathlib import Path; Path('src/apps/$*/$*.tmp').unlink(missing_ok=True)"

src/apps/irc/main.o: src/system/user/sys_api.h src/system/user/window_api.h

.PHONY: test-irc
test-irc:
	sh src/apps/irc/tests/run_tests.sh

src/apps/chess/piece_assets.h: src/apps/chess/embed_assets.py $(wildcard src/apps/chess/assets/*.png)
	$(PYTHON) src/apps/chess/embed_assets.py $@
src/apps/chess/main.o: src/apps/chess/piece_assets.h
src/apps/chess/main.o src/apps/chess/engine.o: src/apps/chess/engine.h
chess.bin: src/apps/chess/engine.o

src/apps/sound/mp3.o: CFLAGS += -Isrc/apps/sound/compat
src/apps/sound/mp3.o: src/apps/sound/mp3.h src/apps/sound/upstream/minimp3.h src/apps/sound/compat/string.h src/apps/sound/compat/stdlib.h
src/apps/sound/main.o: src/apps/sound/mp3.h
sound.bin: src/apps/sound/mp3.o

SYNDIG_DIR := src/apps/syndig
SYNDIG_C := \
    $(SYNDIG_DIR)/main.c \
    $(SYNDIG_DIR)/midi_file.c \
    $(SYNDIG_DIR)/instruments.c \
    $(SYNDIG_DIR)/opl.c \
    $(SYNDIG_DIR)/compat/runtime.c \
    $(SYNDIG_DIR)/compat/div64.c \
    $(SYNDIG_DIR)/upstream/buffer.c \
    $(SYNDIG_DIR)/upstream/channel.c \
    $(SYNDIG_DIR)/upstream/compressor.c \
    $(SYNDIG_DIR)/upstream/envelope.c \
    $(SYNDIG_DIR)/upstream/hertz.c \
    $(SYNDIG_DIR)/upstream/lane.c \
    $(SYNDIG_DIR)/upstream/midi.c \
    $(SYNDIG_DIR)/upstream/oscillator.c \
    $(SYNDIG_DIR)/upstream/polyphony.c
SYNDIG_OBJ := $(APP_CRT0) $(SYNDIG_C:.c=.o) $(APP_RUNTIME)
SYNDIG_HEADERS := $(wildcard $(SYNDIG_DIR)/*.h $(SYNDIG_DIR)/compat/*.h $(SYNDIG_DIR)/upstream/*.h)
$(SYNDIG_C:.c=.o): $(SYNDIG_HEADERS)
$(SYNDIG_DIR)/main.o: src/system/graphics/wm/theme.h

syndig.bin: Makefile $(SYNDIG_OBJ)
	$(LD) $(LDFLAGS) --omagic -Ttext 0xC00000 -e _start $(filter %.o,$^) -o $(SYNDIG_DIR)/syndig.tmp
	$(OBJCOPY) -O binary --remove-section=.bss --remove-section=.reloc $(SYNDIG_DIR)/syndig.tmp $@
	$(PYTHON) -c "from pathlib import Path; Path('$(SYNDIG_DIR)/syndig.tmp').unlink(missing_ok=True)"

NIXPLORER_DIR := src/apps/nixplorer
BROWSER_C := $(NIXPLORER_DIR)/browser/main.c \
             $(NIXPLORER_DIR)/engine/net/http.c \
             $(NIXPLORER_DIR)/engine/net/response.c \
             $(NIXPLORER_DIR)/engine/net/url.c \
             $(NIXPLORER_DIR)/engine/platform/tls.c \
             $(NIXPLORER_DIR)/engine/platform/tls_heap.c \
             $(NIXPLORER_DIR)/engine/platform/tcp.c \
             $(NIXPLORER_DIR)/engine/parser/html.c \
             $(NIXPLORER_DIR)/engine/font/font.c \
             $(NIXPLORER_DIR)/engine/dom/document.c \
             $(NIXPLORER_DIR)/engine/style/style.c \
             $(NIXPLORER_DIR)/engine/style/selectors.c \
             $(NIXPLORER_DIR)/engine/layout/box.c \
             $(NIXPLORER_DIR)/engine/layout/flex.c \
             $(NIXPLORER_DIR)/engine/layout/grid.c \
             $(NIXPLORER_DIR)/engine/parser/css_grid.c \
             $(NIXPLORER_DIR)/engine/parser/css_color.c
BROWSER_OBJ := $(APP_CRT0) $(NIXPLORER_DIR)/engine/platform/trust.o $(BROWSER_C:.c=.o) $(APP_RUNTIME)
BROWSER_HEADERS := $(wildcard $(NIXPLORER_DIR)/engine/*/*.h)
$(BROWSER_C:.c=.o): $(BROWSER_HEADERS)
$(NIXPLORER_DIR)/engine/parser/html.o: $(NIXPLORER_DIR)/engine/parser/entities.inc
$(NIXPLORER_DIR)/engine/parser/css_color.o: $(NIXPLORER_DIR)/engine/parser/colors.inc
src/system/graphics/image/png.o: $(NIXPLORER_DIR)/engine/paint/png.c $(NIXPLORER_DIR)/engine/paint/png.h

$(BROWSER_C:.c=.o): src/system/libraries/tls/tls.h src/system/user/sys_api.h
$(NIXPLORER_DIR)/engine/platform/trust.o: $(NIXPLORER_DIR)/engine/platform/trust.S $(NIXPLORER_DIR)/engine/platform/certificates/ca-bundle.pem
	$(CC) $(CFLAGS) -c $< -o $@

browser.bin: Makefile $(NIXPLORER_DIR)/browser/app.ld $(BROWSER_OBJ) src/system/libraries/tls/libnixeltls.a
	$(LD) $(LDFLAGS) --omagic -T $(NIXPLORER_DIR)/browser/app.ld $(filter %.o,$^) src/system/libraries/tls/libnixeltls.a -o $(NIXPLORER_DIR)/browser/browser.tmp
	$(OBJCOPY) -O binary --remove-section=.bss --remove-section=.reloc $(NIXPLORER_DIR)/browser/browser.tmp $@
	$(PYTHON) -c "from pathlib import Path; Path('$(NIXPLORER_DIR)/browser/browser.tmp').unlink(missing_ok=True)"

# QuarkServe
QUARK_DIR := src/apps/qksrv
QUARK_C := \
    $(QUARK_DIR)/main.c \
    $(QUARK_DIR)/config.c \
    $(QUARK_DIR)/requestbuilder.c \
    $(QUARK_DIR)/404.c \
    $(QUARK_DIR)/logger.c \
    $(QUARK_DIR)/dirlisting.c
QUARK_OBJ := $(APP_CRT0) $(QUARK_C:.c=.o) $(APP_RUNTIME)
$(QUARK_C:.c=.o): $(QUARK_DIR)/quark.h $(QUARK_DIR)/logger.h $(QUARK_DIR)/dirlisting.h
qksrv.bin: Makefile $(QUARK_OBJ)
	$(LD) $(LDFLAGS) --omagic -Ttext 0xC00000 -e _start $(filter %.o,$^) -o $(QUARK_DIR)/qksrv.tmp
	$(OBJCOPY) -O binary --remove-section=.bss --remove-section=.reloc $(QUARK_DIR)/qksrv.tmp $@
	$(PYTHON) -c "from pathlib import Path; Path('$(QUARK_DIR)/qksrv.tmp').unlink(missing_ok=True)"

# QuarkFTP
FTP_DIR := src/apps/qkftp
FTP_C := \
    $(FTP_DIR)/main.c \
    $(FTP_DIR)/commands.c
FTP_OBJ := $(APP_CRT0) $(FTP_C:.c=.o) $(APP_RUNTIME)
$(FTP_C:.c=.o): $(FTP_DIR)/ftp.h

qkftp.bin: Makefile $(FTP_OBJ)
	$(LD) $(LDFLAGS) --omagic -Ttext 0xC00000 -e _start $(filter %.o,$^) -o $(FTP_DIR)/qkftp.tmp
	$(OBJCOPY) -O binary --remove-section=.bss --remove-section=.reloc $(FTP_DIR)/qkftp.tmp $@
	$(PYTHON) -c "from pathlib import Path; Path('$(FTP_DIR)/qkftp.tmp').unlink(missing_ok=True)"

# OpenGL cube: just the app (main + entry). The GL/GLU/GLUT implementation and
# the math live in the system libraries libnixelgl and libnixelm; public GL
# headers are in src/include/GL (already on the global include path).
GLCUBE_DIR := src/apps/glcube
GLCUBE_LIBS := src/system/libraries/gl/libnixelgl.a src/system/libraries/m/libnixelm.a
GLCUBE_OBJ := $(APP_CRT0) $(GLCUBE_DIR)/main.o $(APP_RUNTIME)
$(GLCUBE_DIR)/main.o: CFLAGS += -fno-builtin -fno-stack-protector
$(GLCUBE_DIR)/main.o: src/include/GL/gl.h src/include/GL/glut.h $(GLCUBE_DIR)/texture_data.h
glcube.bin: Makefile $(GLCUBE_DIR)/app.ld $(GLCUBE_OBJ) $(GLCUBE_LIBS)
	$(LD) $(LDFLAGS) --omagic -T $(GLCUBE_DIR)/app.ld -e _start $(filter %.o,$^) $(GLCUBE_LIBS) -o $(GLCUBE_DIR)/glcube.tmp
	$(OBJCOPY) -O binary --remove-section=.bss --remove-section=.reloc $(GLCUBE_DIR)/glcube.tmp $@
	$(PYTHON) -c "from pathlib import Path; Path('$(GLCUBE_DIR)/glcube.tmp').unlink(missing_ok=True)"

# OpenGL scene: a lit, fogged brick-floor scene with a textured gluSphere.
# Same system libraries as glcube; main.c also uses the math library directly.
GLSCENE_DIR := src/apps/glscene
GLSCENE_OBJ := $(APP_CRT0) $(GLSCENE_DIR)/main.o $(APP_RUNTIME)
$(GLSCENE_DIR)/main.o: CFLAGS += -Isrc/system/libraries/m -fno-builtin -fno-stack-protector
$(GLSCENE_DIR)/main.o: src/include/GL/gl.h src/include/GL/glut.h $(GLSCENE_DIR)/boing_data.h $(GLSCENE_DIR)/brick_data.h
glscene.bin: Makefile $(GLSCENE_DIR)/app.ld $(GLSCENE_OBJ) $(GLCUBE_LIBS)
	$(LD) $(LDFLAGS) --omagic -T $(GLSCENE_DIR)/app.ld -e _start $(filter %.o,$^) $(GLCUBE_LIBS) -o $(GLSCENE_DIR)/glscene.tmp
	$(OBJCOPY) -O binary --remove-section=.bss --remove-section=.reloc $(GLSCENE_DIR)/glscene.tmp $@
	$(PYTHON) -c "from pathlib import Path; Path('$(GLSCENE_DIR)/glscene.tmp').unlink(missing_ok=True)"

.PHONY: fastfetch.bin
fastfetch.bin: src/include/os_version.h
	$(MAKE) -C src/apps/fastfetch CC="$(CC)" LD="$(LD)" OBJCOPY="$(OBJCOPY)" NASM="$(NASM)" PYTHON="$(PYTHON)"
	$(PYTHON) -c "from pathlib import Path; Path('fastfetch.bin').write_bytes(Path('src/apps/fastfetch/fastfetch.bin').read_bytes())"

PACKAGE_BINS := pkg.bin fastfetch.bin doom.bin chess.bin hexview.bin
PACKAGE_ARM_NAMES := pkg
PACKAGE_ARM_BINS := $(addsuffix _arm.bin,$(PACKAGE_ARM_NAMES))
PKG_REPO ?= pkg.nixelos.org
PKG_REPO_BASE ?= /repo
src/apps/pkg/main.o: CFLAGS += -DPKG_REPO_HOST='"$(PKG_REPO)"' -DPKG_REPO_BASE='"$(PKG_REPO_BASE)"'

.PHONY: packages packages-x86 packages-arm
packages: $(PACKAGE_BINS) $(PACKAGE_ARM_BINS)
	$(PYTHON) tools/build_packages.py

packages-x86: $(PACKAGE_BINS)
	$(PYTHON) tools/build_packages.py --arch x86

packages-arm: $(PACKAGE_ARM_BINS)
	$(PYTHON) tools/build_packages.py --arch arm

.PHONY: test-packages
test-packages:
	$(PYTHON) tools/tests/test_nixpkg.py

.PHONY: installer
installer:
	$(MAKE) os.img
	$(MAKE) src/boot.bin src/boot_stage2.bin src/kernel/kernel.bin
	$(PYTHON) mkext4.py installer.img --installer --locale "$(LOCALE)"

src/boot.bin: Makefile src/boot/boot.asm
	$(NASM) -f bin src/boot/boot.asm -o $@

src/kernel/kernel.bin: Makefile $(LDSCRIPT) $(KERNEL_OBJ)
	$(LD) $(LDFLAGS) -T $(LDSCRIPT) $(filter %.o,$^) -o src/kernel/kernel.tmp
	$(OBJCOPY) -O binary --remove-section=.bss --remove-section=.reloc src/kernel/kernel.tmp $@
ifeq ($(STARTUP_TRACE),1)
	$(PYTHON) -c "from pathlib import Path; Path('src/kernel/kernel.trace.elf').write_bytes(Path('src/kernel/kernel.tmp').read_bytes())"
endif
	$(PYTHON) -c "from pathlib import Path; Path('src/kernel/kernel.tmp').unlink(missing_ok=True)"

.boot-config: FORCE_IMAGE_CONFIG
	$(PYTHON) -c "from pathlib import Path; p=Path('.boot-config'); value='$(BOOT_TIMEOUT)|$(BOOTARGS)'; p.write_text(value) if not p.exists() or p.read_text()!=value else None"

src/boot_stage2.bin: Makefile .boot-config src/boot/boot_stage2.asm src/kernel/kernel.bin tools/build_boot_stage2.py tools/disk_layout.py
	$(PYTHON) tools/build_boot_stage2.py --nasm "$(NASM)" --boot-timeout $(BOOT_TIMEOUT) --bootargs="$(BOOTARGS)"

RESOURCE_AUDIO := $(shell $(PYTHON) -c "from pathlib import Path; print(' '.join(p.as_posix() for p in Path('resources').rglob('*') if p.is_file() and p.suffix.lower() in {'.mid', '.midi', '.wav', '.mp3'}))")

# Include directories so adding/removing nested firmware also rebuilds the image.
FIRMWARE_INPUTS := $(shell $(PYTHON) -c "from pathlib import Path; print(' '.join(p.as_posix() for p in Path('firmware').rglob('*')))")

DOOM_WADS := $(wildcard doom1.wad doom.wad doom2.wad)

src/kernel/main.o src/system/init/main.o: src/system/init/nixinit.h

# Rebuild the image when switching between GUI and text-only packaging.
.PHONY: FORCE_IMAGE_CONFIG
.gui-config: FORCE_IMAGE_CONFIG
	$(PYTHON) -c "from pathlib import Path; p=Path('.gui-config'); value='$(NOGUI)'; p.write_text(value) if not p.exists() or p.read_text()!=value else None"

os.img: .gui-config firmware $(FIRMWARE_INPUTS) $(DOOM_WADS) $(RESOURCE_AUDIO) resources/chess.bmp resources/twoballs.bmp resources/purpleaero.bmp resources/firstlight.bmp resources/opsec.bmp $(wildcard resources/sdk/*) src/sdk/nixel.h src/sdk/components.h resources Makefile src/boot.bin src/boot_stage2.bin src/kernel/kernel.bin $(APP_BINS) $(wildcard *_arm.bin) mkext4.py tools/disk_layout.py tools/ext4_builder.py
	$(PYTHON) mkext4.py os.img.new $(if $(filter 1,$(NOGUI)),-nogui,) --locale "$(LOCALE)"
	$(PYTHON) -c "from pathlib import Path; Path('os.img.new').replace('os.img')"
	$(MAKE) clean-build

run: os.img
	$(QEMU) $(QEMU_ACCEL_FLAGS) -cpu $(QEMU_CPU) -smp 1 -m $(QEMU_MEMORY) $(QEMU_DRIVE) -netdev user,id=net0,net=$(QEMU_DHCP)$(QEMU_FORWARD) -device $(QEMU_NETCARD),netdev=net0 -vga $(QEMU_VGA) -display $(QEMU_DISPLAY) $(QEMU_AUDIO_FLAGS) -device sb16,audiodev=audio0 $(QEMU_OPL_FLAGS) -serial stdio -rtc base=utc $(QEMU_USB) $(QEMU_EXTRA)

# Host-GPU accelerated 3D: virtio-vga-gl exposes VirGL to the guest.
# Needs a QEMU built with OpenGL. Use QEMU_DISPLAY_3D=egl-headless for no window.
QEMU_DISPLAY_3D ?= sdl,gl=on
run-3d: os.img
	$(QEMU) $(QEMU_ACCEL_FLAGS) -cpu $(QEMU_CPU) -smp 1 -m $(QEMU_MEMORY) $(QEMU_DRIVE) -netdev user,id=net0,net=$(QEMU_DHCP)$(QEMU_FORWARD) -device $(QEMU_NETCARD),netdev=net0 -device virtio-vga-gl -display $(QEMU_DISPLAY_3D) $(QEMU_AUDIO_FLAGS) -device sb16,audiodev=audio0 $(QEMU_OPL_FLAGS) -serial stdio -rtc base=utc $(QEMU_USB) $(QEMU_EXTRA)

clean-build:
	$(PYTHON) -c "from pathlib import Path; pats=('*.o','*.tmp'); [p.unlink() for pat in pats for p in Path('.').rglob(pat) if p.is_file()]; [p.unlink(missing_ok=True) for p in [Path('src/boot.bin'),Path('src/boot_stage2.bin'),Path('src/kernel/kernel.bin')]+[Path(f'{a}.bin') for a in '$(STANDARD_APPS) chess hexview doom syndig browser fastfetch mail sdkhost glcube glscene'.split()]]"

# Everything generated, including ARM outputs. Kept out of clean-build, which
# also runs after every os.img build.
clean: clean-build
	$(PYTHON) -c "import shutil; from pathlib import Path; shutil.rmtree('build', ignore_errors=True); shutil.rmtree('dist', ignore_errors=True); [Path(p).unlink(missing_ok=True) for p in 'os.img os.img.new installer.img $(APP_BINS) $(ARM_APP_BINS) src/include/os_version.h src/include/locale_data.h src/include/i18n_ids.h src/apps/chess/piece_assets.h $(addprefix $(WIFI_SECURITY_DIR)/,wpa2.d ccmp.d handshake.d wolf_aes.d wolf_sha256.d)'.split()]"

src/kernel/net/broadcom/b44.o: src/kernel/net/broadcom/b44.h src/kernel/net/broadcom/b44_regs.h src/kernel/hal/net_types.h
src/kernel/hal/net.o: src/kernel/net/broadcom/b44.h

src/kernel/drivers/hda.o: src/kernel/drivers/hda.h src/kernel/hal/audio.h
src/kernel/hal/audio.o: src/kernel/drivers/hda.h

$(KERNEL_C:.c=.o): src/kernel/drivers/pci.h src/kernel/drivers/delay.h
src/kernel/net/broadcom/tg3.o: src/kernel/net/broadcom/tg3_regs.h

src/kernel/net/broadcom/tg3.o src/kernel/net/phys/broadcom.o: src/kernel/net/phys/broadcom.h

$(KERNEL_C:.c=.o): src/kernel/hal/net.h src/kernel/hal/net_types.h
src/kernel/net/amd/pcnet.o: src/kernel/net/amd/pcnet.h
src/kernel/net/intel/e1000.o: src/kernel/net/intel/e1000.h
$(ARCH_DIR)/irq.o $(ARCH_DIR)/idt.o src/kernel/hal/net.o src/kernel/net/intel/e1000.o src/kernel/net/amd/pcnet.o: $(ARCH_DIR)/irq.h
src/kernel/net/realtek/r8169.o src/kernel/net/broadcom/b44.o src/kernel/net/broadcom/tg3.o: $(ARCH_DIR)/irq.h
src/kernel/net/realtek/r8169.o: src/kernel/net/realtek/r8169.h
src/kernel/net/broadcom/tg3.o: src/kernel/net/broadcom/tg3.h
src/kernel/hal/net.o: src/kernel/net/amd/pcnet.h src/kernel/net/intel/e1000.h src/kernel/net/broadcom/tg3.h src/kernel/net/realtek/r8169.h

$(KERNEL_C:.c=.o): src/kernel/hal/video.h
src/kernel/hal/video.o src/kernel/drivers/display/vga.o src/kernel/drivers/display/qemu.o: src/kernel/drivers/display/video_drivers.h

$(KERNEL_C:.c=.o): src/kernel/fs.h src/kernel/users.h src/kernel/types.h src/kernel/drivers/display.h
src/kernel/drivers/display/virtio_gpu.o: src/kernel/drivers/display/video_drivers.h

# Native settings controls and their driver interfaces.
src/system/graphics/settings/settings.o: src/system/graphics/settings/settings.h src/kernel/hal/video.h src/kernel/hal/net.h src/kernel/hal/audio.h src/system/graphics/wm/theme.h
src/system/graphics/wm/start.o src/system/graphics/wm/wm.o: src/system/graphics/settings/settings.h src/system/graphics/wm/start.h
src/kernel/hal/video.o: src/kernel/hal/video.h

src/kernel/net/dhcp.o: src/kernel/net/dhcp.h src/kernel/net/udp.h src/kernel/net/ipv4.h
src/kernel/net/ipv4.o src/kernel/hal/net.o: src/kernel/net/ipv4.h src/kernel/net/dhcp.h

src/kernel/drivers/display/intel_gma.o: src/kernel/drivers/display/video_drivers.h src/kernel/hal/video.h src/kernel/drivers/pci.h
src/system/graphics/settings/settings.o: src/kernel/hal/video.h

src/kernel/drivers/display/intel_gma.o src/kernel/drivers/display/i915/i915.o: src/kernel/drivers/display/i915/i915.h src/kernel/drivers/display/i915/i915_regs.h

DOOM_DIR := src/apps/doom
DOOM_ENGINE := \
    dummy am_map doomdef doomstat dstrings d_event d_items d_iwad \
    d_loop d_main d_mode d_net f_finale f_wipe g_game hu_lib \
    hu_stuff info i_cdmus i_endoom i_joystick i_scale i_sound i_system \
    i_timer memio m_argv m_bbox m_cheat m_config m_controls m_fixed \
    m_menu m_misc m_random p_ceilng p_doors p_enemy p_floor p_inter \
    p_lights p_map p_maputl p_mobj p_plats p_pspr p_saveg p_setup \
    p_sight p_spec p_switch p_telept p_tick p_user r_bsp r_data \
    r_draw r_main r_plane r_segs r_sky r_things sha1 sounds \
    statdump st_lib st_stuff s_sound tables v_video wi_stuff w_checksum \
    w_file w_main w_wad z_zone w_file_stdc i_input i_video doomgeneric
DOOM_OBJ := $(APP_CRT0) $(DOOM_DIR)/platform.o $(DOOM_DIR)/audio.o \
            $(DOOM_DIR)/compat/libc.o $(addprefix $(DOOM_DIR)/doomgeneric/,$(addsuffix .o,$(DOOM_ENGINE)))
$(DOOM_OBJ): CFLAGS += -Isrc/apps/doom/compat -DNIXEL_DOOM -DFEATURE_SOUND -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -fno-builtin -fno-stack-protector
$(DOOM_OBJ): $(wildcard src/apps/doom/compat/*.h src/apps/doom/compat/sys/*.h src/apps/doom/doomgeneric/*.h)
doom.bin: Makefile $(DOOM_OBJ)
	$(LD) $(LDFLAGS) --omagic -Ttext 0xC00000 -e _start $(filter %.o,$^) -o $(DOOM_DIR)/doom.tmp
	$(OBJCOPY) -O binary --remove-section=.bss $(DOOM_DIR)/doom.tmp $@

.PHONY: doom-data
doom-data:
	$(PYTHON) tools/fetch_doom_shareware.py

src/system/services/audio/mixer.o src/system/services/audio/system_sound.o src/kernel/main.o src/kernel/syscall.o src/system/graphics/wm/wm.o src/system/graphics/settings/settings.o: src/system/services/audio/mixer.h src/system/user/audio_api.h
src/kernel/hal/audio.o src/kernel/drivers/hda.o src/kernel/drivers/pc_speaker.o src/system/services/audio/mixer.o: src/kernel/hal/audio.h

.PHONY: test-audio
test-audio:
	sh src/system/services/audio/tests/run_mixer_tests.sh
	sh src/apps/doom/tests/run_audio_tests.sh

.PHONY: test-usb
.PHONY: test-usb-native
test-usb-native:
	sh src/kernel/drivers/usb/tests/run_native_tests.sh

.PHONY: test-uvc
test-uvc:
	$(CC) -std=c99 -Wall -Wextra -Werror src/kernel/drivers/usb/tests/uvc_test.c src/kernel/drivers/usb/uvc_proto.c -o /tmp/nixel-test-uvc
	/tmp/nixel-test-uvc

src/kernel/drivers/usb/uvc.o src/kernel/drivers/usb/uvc_proto.o src/kernel/drivers/usb/ehci.o: src/kernel/drivers/usb/uvc.h src/kernel/drivers/usb/uvc_proto.h src/kernel/drivers/usb/ehci.h

.PHONY: test-usb-handoff
test-usb-handoff:
	sh src/kernel/drivers/usb/tests/run_handoff_tests.sh

test-usb:
	sh src/kernel/drivers/usb/tests/run_tests.sh

.PHONY: test-usb-enumeration
.PHONY: test-usb-reset
test-usb-reset:
	$(PYTHON) tools/tests/test_usb_global_reset.py

test-usb-enumeration:
	$(PYTHON) tools/tests/test_usb_enumeration.py
	$(PYTHON) tools/tests/test_usb_port_changes.py

.PHONY: test-boot-layout
test-boot-layout:
	$(PYTHON) tools/tests/test_disk_layout.py

.PHONY: test-ext4
test-ext4:
	$(PYTHON) tools/tests/test_ext4.py

# Shared native UI palette dependencies.
src/kernel/login.o src/apps/notepad/main.o src/apps/viewer/viewer.o src/apps/calc/main.o src/apps/mines/main.o src/apps/hexview/main.o src/apps/files/main.o src/apps/floppy_debug/main.o src/system/graphics/dialog/shutdown.o src/apps/sound/main.o src/apps/chess/main.o src/apps/irc/main.o src/apps/oobe/main.o src/apps/sysdiag/main.o src/apps/nixplorer/browser/main.o: src/system/graphics/wm/theme.h

src/system/graphics/terminal/terminal.o: src/system/graphics/wm/theme.h

# Public ABI headers affect every application, including compatibility wrappers.
$(KERNEL_C:.c=.o) $(STANDARD_APPS:%=src/apps/%/main.o) $(PACKAGE_APPS:%=src/apps/%/main.o) $(BROWSER_OBJ) $(SYNDIG_OBJ) $(QUARK_OBJ) $(FTP_OBJ) $(DOOM_OBJ): src/system/user/sys_api.h
src/kernel/syscall.o: src/kernel/syscall_policy.h src/kernel/users.h

.PHONY: test-privileges
test-privileges:
	sh src/kernel/tests/run_privilege_tests.sh "$(PYTHON)"

src/system/graphics/dialog/shutdown.o src/system/graphics/session.o src/system/graphics/wm/start.o: src/system/graphics/dialog/shutdown.h

src/kernel/drivers/display/font.o src/kernel/drivers/power.o src/system/graphics/fonts/univers85ebo_16.o src/system/graphics/widgets.o src/system/graphics/wm/wm.o src/system/graphics/wm/presentation.o src/system/graphics/text_layout.o: src/system/graphics/text_layout.h src/kernel/drivers/display/font.h

# Native b43 firmware parsing and boot, exercised with a register model.
.PHONY: test-b43
test-b43:
	$(CC) -std=c99 -Wall -Wextra -Werror src/kernel/net/wireless/broadcom/b43/tests/firmware_test.c src/kernel/net/wireless/broadcom/b43/b43_firmware.c -o /tmp/nixel-test-b43
	/tmp/nixel-test-b43
	$(CC) -std=c99 -Wall -Wextra -Werror src/kernel/net/wireless/broadcom/b43/tests/boot_test.c src/kernel/net/wireless/broadcom/b43/b43_boot.c src/kernel/net/wireless/broadcom/b43/b43_firmware.c -o /tmp/nixel-test-b43-boot
	/tmp/nixel-test-b43-boot

src/kernel/net/wireless/broadcom/b43/b43.o src/kernel/net/wireless/broadcom/b43/b43_firmware.o src/kernel/net/wireless/broadcom/b43/b43_boot.o src/kernel/hal/wifi.o: src/kernel/net/wireless/broadcom/b43/b43.h
src/kernel/net/wireless/broadcom/b43/b43_boot.o: src/kernel/net/wireless/broadcom/b43/b43_boot.h
src/system/shell/commands.o: src/kernel/hal/wifi.h src/kernel/net/wireless/broadcom/b43/b43.h
src/kernel/hal/wifi.o src/system/graphics/settings/settings.o src/system/graphics/wm/wm.o: src/kernel/hal/wifi.h

IWLEGACY_DIR := src/kernel/net/wireless/intel/iwlegacy
IWLEGACY_STATION := $(IWLEGACY_DIR)/station.c $(wildcard $(IWLEGACY_DIR)/station/*.c)
IWLEGACY_NATIVE := $(IWLEGACY_DIR)/3945.c $(IWLEGACY_DIR)/firmware.c $(IWLEGACY_DIR)/eeprom.c $(IWLEGACY_DIR)/bsm.c $(IWLEGACY_DIR)/rx.c $(IWLEGACY_DIR)/session.c $(IWLEGACY_DIR)/command.c $(IWLEGACY_DIR)/scan.c $(IWLEGACY_DIR)/power.c $(IWLEGACY_DIR)/tx.c $(IWLEGACY_DIR)/bss.c $(IWLEGACY_DIR)/rsn.c
$(IWLEGACY_DIR)/iwlegacy.o $(IWLEGACY_DIR)/device.o $(IWLEGACY_DIR)/pci_power.o $(IWLEGACY_STATION:.c=.o) $(IWLEGACY_NATIVE:.c=.o): $(IWLEGACY_DIR)/station/private.h $(IWLEGACY_DIR)/bss.h $(IWLEGACY_DIR)/iwlegacy.h $(IWLEGACY_DIR)/internal.h $(IWLEGACY_DIR)/csr.h $(IWLEGACY_DIR)/prph.h $(IWLEGACY_DIR)/rx.h $(IWLEGACY_DIR)/session.h $(IWLEGACY_DIR)/fh.h $(IWLEGACY_DIR)/command.h $(IWLEGACY_DIR)/scan.h $(IWLEGACY_DIR)/station.h $(IWLEGACY_DIR)/tx.h
src/kernel/hal/net.o src/kernel/hal/wifi.o src/system/shell/commands.o src/system/graphics/settings/settings.o src/system/graphics/wm/wm.o: $(IWLEGACY_DIR)/iwlegacy.h $(IWLEGACY_DIR)/scan.h $(IWLEGACY_DIR)/station.h
.PHONY: test-iwlegacy
test-iwlegacy:
	$(CC) -O2 -fno-builtin -shared -fPIC -DWOLFSSL_USER_SETTINGS -Isrc/kernel/net/wireless/security -Isrc/system/libraries/tls/vendor/wolfssl src/kernel/net/wireless/security/wpa2.c src/kernel/net/wireless/security/ccmp.c src/kernel/net/wireless/security/handshake.c $(addprefix src/system/libraries/tls/vendor/wolfssl/wolfcrypt/src/,$(addsuffix .c,sha sha256 hmac hash pwdbased aes)) -o /tmp/nixel-test-iwlegacy-crypto.so
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror $(IWLEGACY_DIR)/tests/3945_test.c $(IWLEGACY_NATIVE) -o /tmp/nixel-test-iwlegacy
	/tmp/nixel-test-iwlegacy
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -fno-pie -no-pie $(IWLEGACY_DIR)/tests/pci_test.c $(IWLEGACY_NATIVE) -o /tmp/nixel-test-iwlegacy-pci
	/tmp/nixel-test-iwlegacy-pci
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror $(IWLEGACY_DIR)/tests/transport_test.c $(IWLEGACY_NATIVE) -o /tmp/nixel-test-iwlegacy-transport
	/tmp/nixel-test-iwlegacy-transport
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -fno-pie -no-pie $(IWLEGACY_DIR)/tests/device_test.c $(IWLEGACY_DIR)/pci_power.c $(IWLEGACY_NATIVE) $(IWLEGACY_STATION) src/kernel/net/wireless/ieee80211.c /tmp/nixel-test-iwlegacy-crypto.so -o /tmp/nixel-test-iwlegacy-device
	/tmp/nixel-test-iwlegacy-device
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror $(IWLEGACY_DIR)/tests/scan_test.c $(IWLEGACY_NATIVE) -o /tmp/nixel-test-iwlegacy-scan
	/tmp/nixel-test-iwlegacy-scan
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror $(IWLEGACY_DIR)/tests/power_bridge_test.c $(IWLEGACY_DIR)/power.c src/kernel/net/wireless/ieee80211.c -o /tmp/nixel-test-iwlegacy-power
	/tmp/nixel-test-iwlegacy-power
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror $(IWLEGACY_DIR)/tests/station_test.c $(IWLEGACY_NATIVE) $(IWLEGACY_STATION) src/kernel/net/wireless/ieee80211.c /tmp/nixel-test-iwlegacy-crypto.so -o /tmp/nixel-test-iwlegacy-station
	/tmp/nixel-test-iwlegacy-station
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror $(IWLEGACY_DIR)/tests/bss_test.c $(IWLEGACY_DIR)/bss.c -o /tmp/nixel-test-iwlegacy-bss
	/tmp/nixel-test-iwlegacy-bss
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror $(IWLEGACY_DIR)/tests/station_protocol_test.c $(IWLEGACY_NATIVE) $(IWLEGACY_STATION) src/kernel/net/wireless/ieee80211.c /tmp/nixel-test-iwlegacy-crypto.so -o /tmp/nixel-test-iwlegacy-protocol
	/tmp/nixel-test-iwlegacy-protocol

# Reusable user-space TLS library; applications opt in by linking this archive.
ifeq ($(ARCH),i386)
include src/system/libraries/tls/tls.mk

# Reusable user-space math and OpenGL libraries; apps opt in by linking them.
include src/system/libraries/m/m.mk
include src/system/libraries/gl/gl.mk
endif


.PHONY: test-browser-https
test-browser-https: browser.bin
	$(PYTHON) src/apps/nixplorer/tests/run_tests.py

.PHONY: test-paging
test-paging:
	CC="$(CC)" LD="$(LD)" NASM="$(NASM)" QEMU="$(QEMU)" $(PYTHON) tools/tests/test_paging.py

# The generic C rule does not track included headers.
$(ARCH_DIR)/paging.o src/kernel/syscall.o: $(ARCH_DIR)/paging.h src/kernel/mm.h src/system/user/sys_api.h
src/apps/doom/compat/libc.o: src/system/user/sys_api.h

# Reuse wolfCrypt SHA-1/HMAC/PBKDF2 with a kernel-only, allocation-free config.
# Separate objects prevent the TLS client's settings/allocator from leaking in.
WIFI_SECURITY_DIR := src/kernel/net/wireless/security
WIFI_CRYPTO_VENDOR := src/system/libraries/tls/vendor/wolfssl
WIFI_CRYPTO_OBJECTS := $(addprefix $(WIFI_SECURITY_DIR)/wolf_,$(addsuffix .o,sha sha256 hmac hash pwdbased aes))
WIFI_CRYPTO_FLAGS := -U__unix__ -U__linux__ -DWOLFSSL_USER_SETTINGS -I$(WIFI_SECURITY_DIR) -Isrc/system/libraries/tls/compat -I$(WIFI_CRYPTO_VENDOR) -fno-builtin -fno-stack-protector
KERNEL_OBJ += $(WIFI_SECURITY_DIR)/wpa2.o $(WIFI_SECURITY_DIR)/ccmp.o $(WIFI_SECURITY_DIR)/handshake.o $(WIFI_CRYPTO_OBJECTS)
$(KERNEL_OBJ): CFLAGS += -Os
src/kernel/kernel.bin: $(WIFI_SECURITY_DIR)/wpa2.o $(WIFI_SECURITY_DIR)/ccmp.o $(WIFI_SECURITY_DIR)/handshake.o $(WIFI_CRYPTO_OBJECTS)
$(WIFI_SECURITY_DIR)/wpa2.o $(WIFI_SECURITY_DIR)/ccmp.o $(WIFI_SECURITY_DIR)/handshake.o: CFLAGS += $(WIFI_CRYPTO_FLAGS)
$(WIFI_SECURITY_DIR)/wpa2.o: $(WIFI_SECURITY_DIR)/wpa2.c $(WIFI_SECURITY_DIR)/wpa2.h $(WIFI_SECURITY_DIR)/user_settings.h
$(WIFI_SECURITY_DIR)/ccmp.o: $(WIFI_SECURITY_DIR)/ccmp.c $(WIFI_SECURITY_DIR)/ccmp.h $(WIFI_SECURITY_DIR)/wpa2.h $(WIFI_SECURITY_DIR)/user_settings.h
$(WIFI_SECURITY_DIR)/handshake.o: $(WIFI_SECURITY_DIR)/handshake.c $(WIFI_SECURITY_DIR)/handshake.h $(WIFI_SECURITY_DIR)/ccmp.h $(WIFI_SECURITY_DIR)/wpa2.h $(WIFI_SECURITY_DIR)/user_settings.h
$(WIFI_CRYPTO_OBJECTS): $(WIFI_SECURITY_DIR)/user_settings.h Makefile
$(WIFI_SECURITY_DIR)/wolf_%.o: $(WIFI_CRYPTO_VENDOR)/wolfcrypt/src/%.c
	$(CC) $(CFLAGS) $(WIFI_CRYPTO_FLAGS) -MMD -MP -c $< -o $@
-include $(WIFI_CRYPTO_OBJECTS:.o=.d)
.PHONY: test-wifi-crypto
test-wifi-crypto:
	CC="$(CC)" $(PYTHON) $(WIFI_SECURITY_DIR)/tests/test_wpa2.py

src/kernel/net/wireless/ieee80211.o: src/kernel/net/wireless/ieee80211.h

src/kernel/hal/wifi.o src/system/shell/commands.o src/system/graphics/settings/settings.o src/system/graphics/wm/wm.o: $(IWLEGACY_DIR)/scan.h $(IWLEGACY_DIR)/command.h $(IWLEGACY_DIR)/rx.h
$(WIFI_SECURITY_DIR)/%.o: $(WIFI_SECURITY_DIR)/%.c
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@
-include $(WIFI_SECURITY_DIR)/wpa2.d $(WIFI_SECURITY_DIR)/ccmp.d $(WIFI_SECURITY_DIR)/handshake.d

# Dedicated read-only Wi-Fi diagnostics command.
src/system/shell/commands.o src/system/shell/wifi_commands.o: src/system/shell/wifi_commands.h
src/system/shell/wifi_commands.o: src/kernel/hal/wifi.h src/kernel/net/wireless/broadcom/b43/b43.h $(IWLEGACY_DIR)/iwlegacy.h $(IWLEGACY_DIR)/scan.h
.PHONY: test-wifi-status
test-wifi-status:
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror src/system/shell/tests/wifi_status_test.c src/system/shell/wifi_commands.c -o /tmp/nixel-test-wifi-status
	/tmp/nixel-test-wifi-status

.PHONY: test-mmio-paging
test-mmio-paging:
	CC="$(CC)" LD="$(LD)" NASM="$(NASM)" QEMU="$(QEMU)" $(PYTHON) tools/tests/test_mmio_paging.py

$(IWLEGACY_DIR)/iwlegacy.o $(IWLEGACY_DIR)/device.o: src/kernel/mm.h

# Upstream timing-noise collection MUST be built without optimization.
JITTER_DIR := src/kernel/crypto/vendor/jitterentropy
JITTER_C := $(wildcard $(JITTER_DIR)/src/*.c)
ENTROPY_OBJ := src/kernel/crypto/entropy.o src/kernel/crypto/entropy-platform.o src/kernel/crypto/div64.o $(JITTER_C:.c=.o)
$(JITTER_C:.c=.o): CFLAGS += -O0 -fwrapv -DJENT_NIXEL -Isrc/kernel/crypto -I$(JITTER_DIR)
src/kernel/crypto/entropy.o: CFLAGS += -DJENT_NIXEL -Isrc/kernel/crypto -I$(JITTER_DIR)
$(ENTROPY_OBJ): src/kernel/crypto/entropy.h src/kernel/crypto/jitterentropy-platform.h $(JITTER_DIR)/jitterentropy.h $(wildcard $(JITTER_DIR)/src/*.h)
src/kernel/hal/wifi.o: src/kernel/crypto/entropy.h
src/kernel/kernel.bin: $(ENTROPY_OBJ)

src/kernel/crypto/div64.o: src/system/libraries/tls/div64.c
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: run-3d test-entropy test-entropy-qemu
test-entropy:
	CC="$(CC)" $(PYTHON) tools/tests/test_entropy.py
test-entropy-qemu:
	CC="$(CC)" LD="$(LD)" NASM="$(NASM)" QEMU="$(QEMU)" $(PYTHON) tools/tests/test_entropy_qemu.py

.PHONY: test-wifi-network
test-wifi-network:
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -Wno-pointer-to-int-cast src/kernel/net/tests/wifi_delivery_test.c src/kernel/net/ipv4.c src/kernel/net/udp.c src/kernel/net/dns.c -o /tmp/nixel-wifi-delivery
	/tmp/nixel-wifi-delivery
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror src/kernel/net/tests/dhcp_options_test.c -o /tmp/nixel-dhcp-options
	/tmp/nixel-dhcp-options

MAIL_OBJ := $(APP_CRT0) src/apps/mail/discovery.o $(NIXPLORER_DIR)/engine/net/response.o src/apps/mail/main.o src/apps/mail/mail.o src/apps/mail/render.o \
 $(NIXPLORER_DIR)/engine/platform/tls.o $(NIXPLORER_DIR)/engine/platform/tls_heap.o \
 $(NIXPLORER_DIR)/engine/platform/trust.o $(NIXPLORER_DIR)/engine/parser/html.o \
 $(NIXPLORER_DIR)/engine/dom/document.o $(NIXPLORER_DIR)/engine/font/font.o $(APP_RUNTIME)
src/apps/mail/main.o: src/apps/mail/discovery.h src/apps/mail/mail.h src/apps/mail/render.h $(BROWSER_HEADERS) src/system/user/sys_api.h src/system/graphics/wm/theme.h
src/apps/mail/render.o: src/apps/mail/render.h src/apps/mail/mail.h $(BROWSER_HEADERS)
src/apps/mail/discovery.o: src/apps/mail/discovery.h src/apps/mail/mail.h
src/apps/mail/mail.o: src/apps/mail/mail.h
mail.bin: Makefile $(NIXPLORER_DIR)/browser/app.ld $(MAIL_OBJ) src/system/libraries/tls/libnixeltls.a
	$(LD) $(LDFLAGS) --omagic -T $(NIXPLORER_DIR)/browser/app.ld $(filter %.o,$^) src/system/libraries/tls/libnixeltls.a -o src/apps/mail/mail.tmp
	$(OBJCOPY) -O binary --remove-section=.bss --remove-section=.reloc src/apps/mail/mail.tmp $@
	$(PYTHON) -c "from pathlib import Path; Path('src/apps/mail/mail.tmp').unlink(missing_ok=True)"
.PHONY: test-mail
test-mail:
	$(CC) -std=c99 -Wall -Wextra -Werror src/apps/mail/mail.c src/apps/mail/discovery.c src/apps/mail/tests/test_discovery.c -o /tmp/nixel-test-mail-discovery
	/tmp/nixel-test-mail-discovery
	$(CC) -std=c99 -Wall -Wextra -Werror src/apps/mail/mail.c src/apps/mail/tests/test_mail.c -o /tmp/nixel-test-mail
	/tmp/nixel-test-mail
	$(CC) -std=c99 -Wall -Wextra -Werror src/apps/mail/mail.c src/apps/mail/render.c $(NIXPLORER_DIR)/engine/dom/document.c $(NIXPLORER_DIR)/engine/parser/html.c $(NIXPLORER_DIR)/engine/font/font.c src/apps/mail/tests/test_render.c -o /tmp/nixel-test-mail-render
	/tmp/nixel-test-mail-render

.PHONY: test-mail-gui
test-mail-gui:
	$(CC) -std=c99 -Wall -Wextra -Werror src/apps/mail/mail.c src/apps/mail/render.c $(NIXPLORER_DIR)/engine/dom/document.c $(NIXPLORER_DIR)/engine/parser/html.c $(NIXPLORER_DIR)/engine/font/font.c src/apps/mail/discovery.c src/apps/nixplorer/engine/net/response.c src/apps/mail/tests/test_gui.c -o /tmp/nixel-test-mail-gui
	/tmp/nixel-test-mail-gui

# On-device SDK: native C subset compiler, visual designer and app runtime.
SDK_HEADERS := src/sdk/ui.h src/sdk/image.h src/sdk/compiler.h src/sdk/design.h src/sdk/editor.h src/sdk/components.h src/sdk/objects.h src/sdk/project.h
src/apps/ncc/main.o src/apps/designer/main.o src/apps/sdkhost/main.o src/sdk/ui.o src/sdk/compiler.o src/sdk/design.o src/sdk/editor.o src/sdk/objects.o src/sdk/project.o: $(SDK_HEADERS)
src/sdk/ui.o src/sdk/objects.o src/apps/sdkhost/main.o: src/system/user/sys_api.h src/system/user/window_api.h src/system/graphics/wm/theme.h
ncc.bin: src/sdk/compiler.o src/sdk/design.o src/sdk/project.o
designer.bin: src/sdk/ui.o src/sdk/compiler.o src/sdk/design.o src/sdk/editor.o src/sdk/project.o
sdkhost.bin: Makefile src/sdk/app.ld $(APP_CRT0) src/apps/sdkhost/main.o src/sdk/ui.o src/sdk/objects.o $(APP_RUNTIME)
	$(LD) $(LDFLAGS) -T src/sdk/app.ld $(filter %.o,$^) -o src/apps/sdkhost/sdkhost.tmp
	$(OBJCOPY) -O binary --remove-section=.bss src/apps/sdkhost/sdkhost.tmp $@
.PHONY: sdk test-sdk
sdk: ncc.bin designer.bin sdkhost.bin
test-sdk: sdk
	$(PYTHON) tools/tests/test_sdk.py

# Account hashing shares the allocation-free wolfCrypt configuration.
src/kernel/users.o: CFLAGS += $(WIFI_CRYPTO_FLAGS)

.PHONY: test-accounts
test-accounts:
	$(CC) -std=c99 -O2 -fno-builtin $(filter-out -Isrc/system/libraries/tls/compat,$(WIFI_CRYPTO_FLAGS)) src/kernel/tests/accounts_test.c $(WIFI_SECURITY_DIR)/wpa2.c $(addprefix $(WIFI_CRYPTO_VENDOR)/wolfcrypt/src/,$(addsuffix .c,sha sha256 hmac hash pwdbased aes)) -o /tmp/nixel-test-accounts
	/tmp/nixel-test-accounts

.PHONY: test-accounts-qemu
test-accounts-qemu: os.img
	$(PYTHON) tools/tests/test_accounts_qemu.py

FULL ?= 0

ARM_CC ?= arm-none-eabi-gcc
QEMU_ARM ?= qemu-system-arm
ARM_UI_TOUCH ?= 0
ARM_DISPLAY_WIDTH ?= 1280
ARM_DISPLAY_HEIGHT ?= 800
ifeq ($(BOARD),iphone3g)
  ARM_CPU_FLAGS := -mcpu=arm1176jzf-s
  ifeq ($(FULL),1)
    ARM_BUILD := build/arm-iphone3g-full
    ARM_BOARD_SRC := src/kernel/board/iphone3g-full
  else
    ARM_BUILD := build/arm-iphone3g
    ARM_BOARD_SRC := src/kernel/board/iphone3g
  endif
else
  ARM_BUILD := build/arm
  ARM_BOARD_SRC := src/kernel/board/$(BOARD)
  ARM_CPU_FLAGS := -mcpu=cortex-a15
endif
ifeq ($(ARM_UI_TOUCH),1)
  ifeq ($(BOARD),virt)
    ARM_BUILD := build/arm-touch
    ARM_DISPLAY_WIDTH := 320
    ARM_DISPLAY_HEIGHT := 480
  endif
endif
ARM_GEN_SRC := src/kernel
ARM_LDSCRIPT := $(ARCH_DIR)/kernel-$(BOARD).ld
ARM_KERNEL := $(ARM_BUILD)/kernel-$(BOARD).elf
ARM_TOOL_PREFIX := $(patsubst %gcc,%,$(patsubst %gcc.exe,%,$(ARM_CC)))
ifeq ($(suffix $(ARM_CC)),.exe)
  ARM_OBJCOPY ?= $(ARM_TOOL_PREFIX)objcopy.exe
else
  ARM_OBJCOPY ?= $(ARM_TOOL_PREFIX)objcopy
endif

ifeq ($(FULL),1)
  ifeq ($(BOARD),iphone3g)
    FULL_CFLAGS := -DBOARD_IPHONE3G=1
  else ifeq ($(BOARD),smdk6410_cruz)
    FULL_CFLAGS := -DBOARD_SMDK6410_CRUZ_FULL=1
  else
    FULL_CFLAGS :=
  endif
else
  FULL_CFLAGS :=
endif
ARM_CFLAGS := $(ARM_CPU_FLAGS) -marm -mfloat-abi=soft -O2 -g \
              -DSTARTUP_TRACE=0 -ffreestanding -fno-pie -fno-common -fno-builtin \
              -Wall -Wextra -nostdlib -Wa,--noexecstack $(FULL_CFLAGS) \
              -I$(ARM_BOARD_SRC) -I$(ARCH_DIR) -I$(ARM_GEN_SRC) -Isrc/system/graphics/fonts -DNIXEL_ARM=1 \
              -DNIXEL_DISPLAY_WIDTH=$(ARM_DISPLAY_WIDTH) -DNIXEL_DISPLAY_HEIGHT=$(ARM_DISPLAY_HEIGHT)
ifeq ($(ARM_UI_TOUCH),1)
  ARM_CFLAGS += -DNIXEL_TOUCH_UI=1 -DNIXEL_TOUCH_NO_TASKBAR=1
endif

ifeq ($(BOARD),iphone3g)
  ifeq ($(FULL),1)
    ARM_HEADERS := $(ARCH_DIR)/mmu.h $(ARCH_DIR)/arch_context.h \
                   $(ARM_GEN_SRC)/task.h $(ARM_GEN_SRC)/scheduler.h \
                   $(ARM_GEN_SRC)/sched_policy.h $(ARM_GEN_SRC)/sched_wide.h \
                   $(ARM_GEN_SRC)/arch/arch.h $(ARM_BOARD_SRC)/serial.h \
                   $(ARM_BOARD_SRC)/uart.h $(ARM_BOARD_SRC)/s5l_vic.h \
                   $(ARM_BOARD_SRC)/s5l_timer.h $(ARM_BOARD_SRC)/s5l_lcd.h \
                   $(ARM_BOARD_SRC)/s5l_power.h
  else
    ARM_HEADERS := $(ARM_GEN_SRC)/types.h $(ARM_GEN_SRC)/arch/arch.h \
                   $(ARM_BOARD_SRC)/uart.h $(ARM_BOARD_SRC)/s5l_vic.h \
                   $(ARM_BOARD_SRC)/s5l_timer.h $(ARM_BOARD_SRC)/s5l_irq.h \
                   $(ARM_BOARD_SRC)/s5l_lcd.h $(ARM_BOARD_SRC)/s5l_ramdisk.h \
                   $(ARM_BOARD_SRC)/s5l_power.h
  endif
else
  ARM_HEADERS := $(ARCH_DIR)/mmu.h $(ARCH_DIR)/gic.h $(ARCH_DIR)/timer.h \
                 $(ARCH_DIR)/arch_context.h $(ARM_GEN_SRC)/task.h $(ARM_GEN_SRC)/scheduler.h \
                 $(ARM_GEN_SRC)/sched_policy.h $(ARM_GEN_SRC)/sched_wide.h \
                 $(ARM_GEN_SRC)/arch/arch.h $(ARM_BOARD_SRC)/serial.h
endif

ARM_CORE_SRC := \
  src/kernel/main.c src/kernel/startup_trace.c src/kernel/syscall.c \
  src/kernel/login.c src/kernel/bootlog.c \
  src/system/init/main.c \
  src/kernel/net/ipv4.c src/kernel/net/etherframe.c src/kernel/net/arp.c \
  src/kernel/net/udp.c src/kernel/net/icmp.c src/kernel/net/tcp.c \
  src/kernel/net/ntp.c src/kernel/net/dhcp.c src/kernel/net/dns.c \
  src/system/shell/commands.c src/system/shell/network_commands.c \
  src/system/shell/wifi_commands.c \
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
  src/kernel/drivers/display/font.c src/kernel/keyboard.c src/kernel/clipboard.c src/kernel/file_open.c \
  src/kernel/hal/audio.c src/kernel/drivers/es1370.c \
  src/system/services/audio/mixer.c src/system/services/audio/system_sound.c \
  src/apps/viewer/viewer.c

ifeq ($(FULL),1)
ARM_CORE_SRC := $(filter-out src/kernel/drivers/es1370.c,$(ARM_CORE_SRC))
endif

ARM_CORE_OBJS := $(patsubst src/%.c,$(ARM_BUILD)/obj/%.o,$(ARM_CORE_SRC))
ARM_WM_OBJS := $(filter $(ARM_BUILD)/obj/system/graphics/wm/%,$(ARM_CORE_OBJS))
$(ARM_WM_OBJS): src/kernel/types.h src/system/graphics/wm/wm.h \
                src/system/graphics/wm/touchui.h \
                src/system/graphics/wm/touchkbd.h

ARM_WOLF_OBJ := $(addprefix $(ARM_BUILD)/wolf/,$(addsuffix .o,sha sha256 hmac hash pwdbased aes))
ARM_WOLF_CFLAGS := -U__unix__ -U__linux__ -DWOLFSSL_USER_SETTINGS \
  -I$(ARM_GEN_SRC)/net/wireless/security -Isrc/system/libraries/tls/compat \
  -Isrc/system/libraries/tls/vendor/wolfssl -fno-stack-protector

ifeq ($(BOARD),iphone3g)
  ifeq ($(FULL),1)
ARM_OBJS := \
  $(ARM_BUILD)/start.o $(ARM_BUILD)/vectors.o $(ARM_BUILD)/task_switch.o \
  $(ARM_BUILD)/boot.o $(ARM_BUILD)/mmu.o $(ARM_BUILD)/arch_cpu.o $(ARM_BUILD)/usermode.o \
  $(ARM_BUILD)/task.o $(ARM_BUILD)/scheduler.o $(ARM_BUILD)/sched_policy.o \
  $(ARM_BUILD)/sched_wide.o $(ARM_BUILD)/memory.o $(ARM_BUILD)/mutex.o $(ARM_BUILD)/fs.o \
  $(ARM_BUILD)/paging.o $(ARM_BUILD)/video.o $(ARM_BUILD)/display.o \
  $(ARM_BUILD)/users.o $(ARM_BUILD)/hw_stubs.o $(ARM_CORE_OBJS) $(ARM_WOLF_OBJ) \
  $(ARM_BUILD)/rtc.o $(ARM_BUILD)/net.o $(ARM_BUILD)/virtio_net.o \
  $(ARM_BUILD)/virtio_rng.o $(ARM_BUILD)/serial.o $(ARM_BUILD)/virtio_gpu.o $(ARM_BUILD)/virtio_input.o \
  $(ARM_BUILD)/input_bridge.o $(ARM_BUILD)/virtio_blk.o $(ARM_BUILD)/s5l_touch.o \
  $(ARM_BUILD)/fbcon.o $(ARM_BUILD)/font_8x8.o \
  $(ARM_BUILD)/debug.o $(ARM_BUILD)/fs_stubs.o $(ARM_BUILD)/virt_pci.o \
  $(ARM_BUILD)/irq_full.o $(ARM_BUILD)/uart.o $(ARM_BUILD)/s5l_vic.o \
  $(ARM_BUILD)/s5l_timer.o $(ARM_BUILD)/s5l_lcd.o $(ARM_BUILD)/s5l_ramdisk.o \
  $(ARM_BUILD)/s5l_power.o $(ARM_BUILD)/s5l_i2c.o $(ARM_BUILD)/s5l_battery.o \
  $(ARM_BUILD)/s5l_sdio.o $(ARM_BUILD)/wifi_fw.o
  else
ARM_OBJS := \
  $(ARM_BUILD)/start.o $(ARM_BUILD)/vectors.o $(ARM_BUILD)/boot.o \
  $(ARM_BUILD)/uart.o $(ARM_BUILD)/s5l_vic.o $(ARM_BUILD)/s5l_timer.o \
  $(ARM_BUILD)/s5l_irq.o $(ARM_BUILD)/s5l_lcd.o $(ARM_BUILD)/s5l_ramdisk.o \
  $(ARM_BUILD)/s5l_power.o $(ARM_BUILD)/font_8x8.o $(ARM_BUILD)/memory.o
  endif
else
ARM_OBJS := \
  $(ARM_BUILD)/start.o $(ARM_BUILD)/vectors.o $(ARM_BUILD)/task_switch.o \
  $(ARM_BUILD)/boot.o $(ARM_BUILD)/mmu.o $(ARM_BUILD)/gic.o $(ARM_BUILD)/timer.o \
  $(ARM_BUILD)/irq.o $(ARM_BUILD)/arch_cpu.o $(ARM_BUILD)/usermode.o \
  $(ARM_BUILD)/task.o $(ARM_BUILD)/scheduler.o $(ARM_BUILD)/sched_policy.o \
  $(ARM_BUILD)/sched_wide.o $(ARM_BUILD)/memory.o $(ARM_BUILD)/mutex.o $(ARM_BUILD)/fs.o \
  $(ARM_BUILD)/paging.o $(ARM_BUILD)/video.o $(ARM_BUILD)/display.o \
  $(ARM_BUILD)/users.o $(ARM_BUILD)/hw_stubs.o $(ARM_CORE_OBJS) $(ARM_WOLF_OBJ) \
  $(ARM_BUILD)/rtc.o $(ARM_BUILD)/virtio_rng.o $(ARM_BUILD)/net.o $(ARM_BUILD)/virtio_net.o \
  $(ARM_BUILD)/serial.o $(ARM_BUILD)/virtio_gpu.o $(ARM_BUILD)/virtio_input.o \
  $(ARM_BUILD)/input_bridge.o $(ARM_BUILD)/virtio_blk.o \
  $(ARM_BUILD)/fbcon.o $(ARM_BUILD)/shell.o $(ARM_BUILD)/font_8x8.o \
  $(ARM_BUILD)/debug.o $(ARM_BUILD)/fs_stubs.o $(ARM_BUILD)/virt_pci.o
endif

.PHONY: arm-kernel run-arm run-arm-gui clean-arm goyave-bootimg

ifeq ($(BOARD),iphone3g)
arm-kernel: $(ARM_KERNEL) $(ARM_BUILD)/kernel-iphone3g.bin

$(ARM_BUILD)/kernel-iphone3g.bin: $(ARM_KERNEL)
	$(ARM_OBJCOPY) -O binary $< $@
else ifeq ($(BOARD),klte)
include src/kernel/board/klte/klte.mk
arm-kernel: klte-bootimg
else ifeq ($(BOARD),goyave)
arm-kernel: $(ARM_KERNEL) $(ARM_BUILD)/kernel-goyave.bin

$(ARM_BUILD)/kernel-goyave.bin: $(ARM_KERNEL)
	$(ARM_OBJCOPY) -O binary $< $@
else ifeq ($(BOARD),smdk6410_cruz)
arm-kernel: $(ARM_KERNEL) $(ARM_BUILD)/kernel-smdk6410_cruz.bin $(ARM_BUILD)/kernel-smdk6410_cruz.uimg

$(ARM_BUILD)/kernel-smdk6410_cruz.bin: $(ARM_KERNEL)
	$(ARM_OBJCOPY) -O binary $< $@

$(ARM_BUILD)/kernel-smdk6410_cruz.uimg: $(ARM_BUILD)/kernel-smdk6410_cruz.bin tools/mkuimage.py
	$(PYTHON) tools/mkuimage.py $< $@ --load 0x50008000 --entry 0x50008000 --name "NixelOS smdk6410_cruz"
else
arm-kernel: $(ARM_KERNEL)
endif

goyave-bootimg: $(ARM_BUILD)/kernel-goyave.bin
	$(PYTHON) tools/goyave_boot.py firmware/goyave/KERNEL.img $(ARM_BUILD)/kernel-goyave.bin $(ARM_BUILD)/KERNEL-nixel.img

$(ARM_BUILD):
	$(PYTHON) -c "from pathlib import Path; Path('$@').mkdir(parents=True, exist_ok=True)"

$(ARM_BUILD)/start.o: $(ARCH_DIR)/start.S | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

ifeq ($(BOARD),iphone3g)
$(ARM_BUILD)/vectors.o: $(ARM_BOARD_SRC)/vectors.S | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@
else
$(ARM_BUILD)/vectors.o: $(ARCH_DIR)/vectors.S | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@
endif

$(ARM_BUILD)/vectors.o: $(VECTORS_SRC) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/task_switch.o: $(ARCH_DIR)/task_switch.S | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

ifeq ($(BOARD),iphone3g)
$(ARM_BUILD)/boot.o: $(ARM_BOARD_SRC)/boot.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/uart.o: $(ARM_BOARD_SRC)/uart.c $(ARM_BOARD_SRC)/uart.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s5l_vic.o: $(ARM_BOARD_SRC)/s5l_vic.c $(ARM_BOARD_SRC)/s5l_vic.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s5l_timer.o: $(ARM_BOARD_SRC)/s5l_timer.c $(ARM_BOARD_SRC)/s5l_timer.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s5l_irq.o: $(ARM_BOARD_SRC)/s5l_irq.c $(ARM_BOARD_SRC)/s5l_irq.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s5l_lcd.o: $(ARM_BOARD_SRC)/s5l_lcd.c $(ARM_BOARD_SRC)/s5l_lcd.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s5l_ramdisk.o: $(ARM_BOARD_SRC)/s5l_ramdisk.c $(ARM_BOARD_SRC)/s5l_ramdisk.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s5l_power.o: $(ARM_BOARD_SRC)/s5l_power.c $(ARM_BOARD_SRC)/s5l_power.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@
else ifeq ($(BOARD),goyave)
$(ARM_BUILD)/head.o: $(ARM_BOARD_SRC)/head.S | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/boot.o: $(ARM_BOARD_SRC)/boot.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/uart.o: $(ARM_BOARD_SRC)/uart.c $(ARM_BOARD_SRC)/uart.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/goyave_display.o: $(ARM_BOARD_SRC)/display.c $(ARM_BOARD_SRC)/display.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/gic.o: $(ARM_BOARD_SRC)/gic.c $(ARM_BOARD_SRC)/gic.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/timer.o: $(ARM_BOARD_SRC)/timer.c $(ARM_BOARD_SRC)/timer.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/i2c.o: $(ARM_BOARD_SRC)/i2c.c $(ARM_BOARD_SRC)/i2c.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/touch.o: $(ARM_BOARD_SRC)/touch.c $(ARM_BOARD_SRC)/touch.h $(ARM_BOARD_SRC)/i2c.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/adi.o: $(ARM_BOARD_SRC)/adi.c $(ARM_BOARD_SRC)/adi.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s5l_i2c.o: $(ARM_BOARD_SRC)/s5l_i2c.c $(ARM_BOARD_SRC)/s5l_i2c.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s5l_battery.o: $(ARM_BOARD_SRC)/s5l_battery.c $(ARM_BOARD_SRC)/s5l_battery.h $(ARM_BOARD_SRC)/s5l_i2c.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s5l_sdio.o: $(ARM_BOARD_SRC)/s5l_sdio.c $(ARM_BOARD_SRC)/s5l_sdio.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/wifi_fw.o: $(ARM_BOARD_SRC)/wifi_fw.S firmware/sd8686.ucode firmware/sd8686_helper.ucode | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@
else ifeq ($(BOARD),virt)
$(ARM_BUILD)/boot.o: $(ARCH_DIR)/boot.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@
endif

ifeq ($(BOARD),smdk6410_cruz)
$(ARM_BUILD)/boot.o: $(ARM_BOARD_SRC)/boot.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/uart.o: $(ARM_BOARD_SRC)/uart.c $(ARM_BOARD_SRC)/uart.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s3c_vic.o: $(ARM_BOARD_SRC)/s3c_vic.c $(ARM_BOARD_SRC)/s3c_vic.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s3c_timer.o: $(ARM_BOARD_SRC)/s3c_timer.c $(ARM_BOARD_SRC)/s3c_timer.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s3c_irq.o: $(ARM_BOARD_SRC)/s3c_irq.c $(ARM_BOARD_SRC)/s3c_irq.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s3c_lcd.o: $(ARM_BOARD_SRC)/s3c_lcd.c $(ARM_BOARD_SRC)/s3c_lcd.h $(ARM_HEADERS) src/system/graphics/fonts/font_8x8.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/rootfs.o: $(ARM_BOARD_SRC)/rootfs.S build/arm-iphone3g-full/root.img | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s3c_touch.o: $(ARM_BOARD_SRC)/s3c_touch.c $(ARM_BOARD_SRC)/s3c_touch.h $(ARM_BOARD_SRC)/s3c_lcd.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@
endif

$(ARM_BUILD)/mmu.o: $(ARCH_DIR)/mmu.c $(ARCH_DIR)/mmu.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

ifneq ($(BOARD),goyave)
$(ARM_BUILD)/gic.o: $(ARCH_DIR)/gic.c $(ARCH_DIR)/gic.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/timer.o: $(ARCH_DIR)/timer.c $(ARCH_DIR)/timer.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@
endif

$(ARM_BUILD)/irq.o: $(ARCH_DIR)/irq.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/irq_full.o: $(ARM_BOARD_SRC)/irq.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/arch_cpu.o: $(ARCH_DIR)/arch_cpu.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/usermode.o: $(ARCH_DIR)/usermode.c $(ARCH_DIR)/usermode.h $(ARM_BOARD_SRC)/fbcon.h $(ARM_GEN_SRC)/task.h $(ARCH_DIR)/timer.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/task.o: $(ARM_GEN_SRC)/task.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/scheduler.o: $(ARM_GEN_SRC)/scheduler.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/sched_policy.o: $(ARM_GEN_SRC)/sched_policy.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/sched_wide.o: $(ARM_GEN_SRC)/sched_wide.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/memory.o: $(ARM_GEN_SRC)/memory.c $(ARM_GEN_SRC)/types.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/mutex.o: $(ARM_GEN_SRC)/mutex.c $(ARM_GEN_SRC)/mutex.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/fs.o: $(ARM_GEN_SRC)/fs.c $(ARM_GEN_SRC)/fs.h $(ARM_GEN_SRC)/users.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -DNIXEL_ARM=1 -c $< -o $@

$(ARM_BUILD)/debug.o: $(ARM_BOARD_SRC)/debug.c $(ARM_BOARD_SRC)/serial.h $(ARM_GEN_SRC)/drivers/serial.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/fs_stubs.o: $(ARM_BOARD_SRC)/fs_stubs.c $(ARM_GEN_SRC)/users.h $(ARM_GEN_SRC)/emergency.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/paging.o: $(ARCH_DIR)/paging.c $(ARM_GEN_SRC)/mm.h $(ARM_GEN_SRC)/arch/arch.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/video.o: $(ARM_BOARD_SRC)/video.c $(ARM_BOARD_SRC)/virtio_gpu.h $(ARM_GEN_SRC)/hal/video.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/display.o: $(ARM_GEN_SRC)/drivers/display.c $(ARM_GEN_SRC)/drivers/display.h $(ARM_GEN_SRC)/mm.h $(ARM_GEN_SRC)/hal/video.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/users.o: $(ARM_GEN_SRC)/users.c $(ARM_GEN_SRC)/users.h $(ARM_GEN_SRC)/fs.h $(ARM_GEN_SRC)/task.h $(ARM_GEN_SRC)/crypto/entropy.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -DNIXEL_ARM=1 $(ARM_WOLF_CFLAGS) -c $< -o $@

$(ARM_BUILD)/wolf/%.o: src/system/libraries/tls/vendor/wolfssl/wolfcrypt/src/%.c | $(ARM_BUILD)
	$(PYTHON) -c "from pathlib import Path; Path('$(@D)').mkdir(parents=True, exist_ok=True)"
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -DNIXEL_ARM=1 $(ARM_WOLF_CFLAGS) -c $< -o $@

$(ARM_BUILD)/hw_stubs.o: $(ARM_BOARD_SRC)/hw_stubs.c $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/obj/%.o: src/%.c | $(ARM_BUILD)
	$(PYTHON) -c "from pathlib import Path; Path('$(@D)').mkdir(parents=True, exist_ok=True)"
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -DNIXEL_ARM=1 -c $< -o $@

$(ARM_BUILD)/serial.o: $(ARM_BOARD_SRC)/serial.c $(ARM_BOARD_SRC)/serial.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/virtio_gpu.o: $(ARM_BOARD_SRC)/virtio_gpu.c $(ARM_BOARD_SRC)/virtio_gpu.h $(ARM_BOARD_SRC)/serial.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/virtio_input.o: $(ARM_BOARD_SRC)/virtio_input.c $(ARM_BOARD_SRC)/virtio_input.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/rtc.o: $(ARM_BOARD_SRC)/rtc.c $(ARM_GEN_SRC)/drivers/rtc.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@
$(ARM_BUILD)/virtio_rng.o: $(ARM_BOARD_SRC)/virtio_rng.c $(ARM_BOARD_SRC)/virtio_rng.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@
$(ARM_BUILD)/net.o: $(ARM_BOARD_SRC)/net.c $(ARM_BOARD_SRC)/virtio_net.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/virtio_net.o: $(ARM_BOARD_SRC)/virtio_net.c $(ARM_BOARD_SRC)/virtio_net.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/input_bridge.o: $(ARM_BOARD_SRC)/input_bridge.c $(ARM_BOARD_SRC)/virtio_input.h $(ARM_GEN_SRC)/drivers/ps2.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/virtio_blk.o: $(ARM_BOARD_SRC)/virtio_blk.c $(ARM_BOARD_SRC)/virtio_blk.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/fbcon.o: $(ARM_BOARD_SRC)/fbcon.c $(ARM_BOARD_SRC)/fbcon.h $(ARM_BOARD_SRC)/virtio_gpu.h src/system/graphics/fonts/font_8x8.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/shell.o: $(ARM_BOARD_SRC)/shell.c $(ARM_BOARD_SRC)/shell.h $(ARM_BOARD_SRC)/fbcon.h $(ARM_BOARD_SRC)/virtio_input.h $(ARM_GEN_SRC)/task.h $(ARCH_DIR)/timer.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/virt_pci.o: $(ARM_BOARD_SRC)/virt_pci.c $(ARM_BOARD_SRC)/virt_pci.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_BUILD)/s5l_touch.o: $(ARM_BOARD_SRC)/s5l_touch.c $(ARM_BOARD_SRC)/s5l_touch.h $(ARM_HEADERS) | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -DNIXEL_KERNEL=1 -c $< -o $@

$(ARM_BUILD)/obj/kernel/hal/audio.o $(ARM_BUILD)/obj/kernel/drivers/es1370.o: \
  src/kernel/hal/audio.h src/kernel/drivers/es1370.h $(ARM_BOARD_SRC)/virt_pci.h
$(ARM_BUILD)/obj/kernel/hal/audio.o $(ARM_BUILD)/obj/kernel/syscall.o \
  $(ARM_BUILD)/obj/system/services/audio/system_sound.o: .audio-debug-config

$(ARM_BUILD)/font_8x8.o: src/system/graphics/fonts/font_8x8.c src/system/graphics/fonts/font_8x8.h | $(ARM_BUILD)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

$(ARM_KERNEL): $(ARM_OBJS) $(ARM_LDSCRIPT) Makefile
	$(ARM_CC) $(ARM_CFLAGS) -T $(ARM_LDSCRIPT) $(ARM_OBJS) -o $@ -Wl,--build-id=none -lgcc

ARM_APP_NAMES := sound userhello memtest crashtest files calc notepad mines hexview taskmgr sysdiag chess oobe setwall ping netdiag http_test curl irc telnetd tunnel lspci demo3d crash_debug shutdown reboot ncc pkg
ARM_APP_BINS := $(addsuffix _arm.bin,$(ARM_APP_NAMES))

.PHONY: arm-apps
arm-apps: $(ARM_APP_BINS)

ARM_APP_DIR := $(ARM_BUILD)/app
ARM_APP_CFLAGS := $(ARM_CPU_FLAGS) -marm -mfloat-abi=soft -O2 -ffreestanding \
  -fno-pie -fno-builtin -nostdlib -Isrc/kernel -Isrc/system/user -Isrc/system/graphics/fonts
$(ARM_APP_DIR)/pkg.o: ARM_APP_CFLAGS += -DPKG_REPO_HOST='"$(PKG_REPO)"' -DPKG_REPO_BASE='"$(PKG_REPO_BASE)"'

$(ARM_APP_DIR):
	$(PYTHON) -c "from pathlib import Path; Path('$@').mkdir(parents=True, exist_ok=True)"

$(ARM_APP_DIR)/crt0.o: src/system/user/crt0_arm.S | $(ARM_APP_DIR)
	$(ARM_CC) $(ARM_APP_CFLAGS) -c $< -o $@

$(ARM_APP_DIR)/runtime.o: src/system/user/runtime.c | $(ARM_APP_DIR)
	$(ARM_CC) $(ARM_APP_CFLAGS) -c $< -o $@

$(ARM_APP_DIR)/chess_engine.o: src/apps/chess/engine.c | $(ARM_APP_DIR)
	$(ARM_CC) $(ARM_APP_CFLAGS) -c $< -o $@

chess_arm.bin: $(ARM_APP_DIR)/chess_engine.o
$(ARM_APP_DIR)/mp3.o: src/apps/sound/mp3.c src/apps/sound/mp3.h src/apps/sound/upstream/minimp3.h src/apps/sound/compat/string.h src/apps/sound/compat/stdlib.h | $(ARM_APP_DIR)
	$(ARM_CC) $(ARM_APP_CFLAGS) -Isrc/apps/sound/compat -c $< -o $@
$(ARM_APP_DIR)/sound.o: src/apps/sound/mp3.h
# Match types.h: newlib's stdint.h would otherwise make 32-bit types long.
$(ARM_APP_DIR)/sound.o $(ARM_APP_DIR)/mp3.o: ARM_APP_CFLAGS += -U__INT32_TYPE__ -D__INT32_TYPE__=int \
  -U__UINT32_TYPE__ "-D__UINT32_TYPE__=unsigned int"
sound_arm.bin: $(ARM_APP_DIR)/mp3.o
ncc_arm.bin: $(ARM_APP_DIR)/ncc_compiler.o $(ARM_APP_DIR)/ncc_design.o $(ARM_APP_DIR)/ncc_project.o

$(ARM_APP_DIR)/ncc_%.o: src/sdk/%.c | $(ARM_APP_DIR)
	$(ARM_CC) $(ARM_APP_CFLAGS) -c $< -o $@

$(ARM_APP_DIR)/%.o: src/apps/%/main.c src/system/user/sys_api.h src/system/user/arch_syscall.h | $(ARM_APP_DIR)
	$(ARM_CC) $(ARM_APP_CFLAGS) -c $< -o $@

$(ARM_APP_BINS): %_arm.bin: $(ARM_APP_DIR)/crt0.o $(ARM_APP_DIR)/%.o $(ARM_APP_DIR)/runtime.o src/system/user/app_arm.ld
	$(ARM_CC) $(ARM_APP_CFLAGS) -T src/system/user/app_arm.ld -e _start $(filter %.o,$^) -o $(ARM_APP_DIR)/$*_arm.elf -lgcc
	$(ARM_OBJCOPY) -O binary $(ARM_APP_DIR)/$*_arm.elf $@

run-arm: $(ARM_BUILD)/kernel-virt.elf
	$(QEMU_ARM) -M virt,highmem=off -cpu cortex-a15 -m 256M -display none -monitor none -serial stdio \
		-global virtio-mmio.force-legacy=false -device virtio-gpu-device \
		-device virtio-keyboard-device -device virtio-tablet-device \
		-device virtio-rng-device $(QEMU_ARM_AUDIO_FLAGS) \
		-netdev user,id=net0 -device virtio-net-device,netdev=net0 \
		-drive file=os.img,format=raw,if=none,id=vblk \
		-device virtio-blk-device,drive=vblk -kernel $<

run-arm-gui: $(ARM_BUILD)/kernel-virt.elf
	$(QEMU_ARM) -M virt,highmem=off -cpu cortex-a15 -m 256M -display sdl -name NixelOS-ARM \
		-global virtio-mmio.force-legacy=false -device virtio-gpu-device \
		-device virtio-keyboard-device -device virtio-tablet-device \
		-device virtio-rng-device $(QEMU_ARM_AUDIO_FLAGS) \
		-netdev user,id=net0 -device virtio-net-device,netdev=net0 \
		-drive file=os.img,format=raw,if=none,id=vblk \
		-device virtio-blk-device,drive=vblk -kernel $< \
		-serial file:$(ARM_BUILD)/run-serial.log

clean-arm:
	$(PYTHON) -c "import shutil; from pathlib import Path; p=Path('$(ARM_BUILD)'); shutil.rmtree(p) if p.exists() else None"
