# i386 ("pc") build: kernel, bootloader, user apps, os.img and QEMU runs.
# Included from the top-level Makefile.

X86_ARCH_DIR := src/kernel/arch/i386
# Editing the build description rebuilds what it describes.
X86_MK := Makefile mk/x86.mk

# User apps bundled into os.img (rules further down).
STANDARD_APPS := files mines calc notepad floppy_debug ping netdiag http_test curl \
                 crash_debug shutdown userhello sound oobe sysdiag reboot setwall \
                 lspci demo3d irc telnetd taskmgr tunnel ncc designer camera pkg panictest
PACKAGE_APPS := chess hexview
APPS := $(STANDARD_APPS) syndig qksrv qkftp glcube glscene
APP_BINS := $(addsuffix .bin,$(APPS)) browser.bin mail.bin sdkhost.bin
# Compiler support routines (memcpy/memset/memmove/memcmp) for freestanding apps.
APP_RUNTIME := src/system/user/runtime.o
APP_CRT0 := src/system/user/crt0.o
APP_LOAD := -Ttext 0xC00000 -e _start

# --------------------------------------------------------------------------
# QEMU
# --------------------------------------------------------------------------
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
# Host-GPU accelerated 3D: virtio-vga-gl exposes VirGL to the guest.
# Needs a QEMU built with OpenGL. Use QEMU_DISPLAY_3D=egl-headless for no window.
QEMU_DISPLAY_3D ?= sdl,gl=on
QEMU_AUDIO_FLAGS = -audiodev $(QEMU_AUDIO_DRIVER),id=audio0 -machine pcspk-audiodev=audio0
QEMU_EXTRA ?=
QEMU_OPL ?= 1
ifeq ($(QEMU_OPL),1)
QEMU_OPL_FLAGS = -device adlib,audiodev=audio0
else
QEMU_OPL_FLAGS =
endif

# KVM probing is deferred (recursive '=') so it only runs when QEMU is launched.
ifeq ($(QEMU_ACCEL),auto)
  QEMU_KVM_AVAILABLE = $(shell $(PYTHON) -c "import os,platform; print(int(platform.system() == 'Linux' and platform.machine().lower() in ('x86_64', 'amd64', 'i386', 'i686') and os.access('/dev/kvm', os.R_OK | os.W_OK)))")
  QEMU_ACCEL_FLAGS = $(if $(filter 1,$(QEMU_KVM_AVAILABLE)),-accel kvm -accel tcg,-accel tcg)
else
  QEMU_ACCEL_FLAGS := -accel $(QEMU_ACCEL)
endif

QEMU_X86_BASE = $(QEMU_ACCEL_FLAGS) -cpu $(QEMU_CPU) -smp 1 -m $(QEMU_MEMORY) \
  -netdev user,id=net0,net=$(QEMU_DHCP)$(QEMU_FORWARD) -device $(QEMU_NETCARD),netdev=net0
QEMU_X86_MACHINE = $(QEMU_X86_BASE) $(QEMU_DRIVE)
QEMU_X86_DEVICES = $(QEMU_AUDIO_FLAGS) -device sb16,audiodev=audio0 $(QEMU_OPL_FLAGS) \
  -serial stdio -rtc base=utc $(QEMU_USB) $(QEMU_EXTRA)

.PHONY: run-3d
run: os.img
	$(QEMU) $(QEMU_X86_MACHINE) -vga $(QEMU_VGA) -display $(QEMU_DISPLAY) $(QEMU_X86_DEVICES)

run-3d: os.img
	$(QEMU) $(QEMU_X86_MACHINE) -device virtio-vga-gl -display $(QEMU_DISPLAY_3D) $(QEMU_X86_DEVICES)

ISO_IMAGE ?= installer.iso
BOOTFLOPPY ?= nixelos-boot.img
QEMU_ISO_TARGET ?= installer-target.img
.PHONY: run-iso
run-iso: $(ISO_IMAGE)
	$(PYTHON) -c "from pathlib import Path; p=Path('$(QEMU_ISO_TARGET)'); p.exists() or open(str(p),'wb').truncate(128*1024*1024)"
	$(QEMU) $(QEMU_X86_BASE) -drive file=$(QEMU_ISO_TARGET),format=raw,index=0,media=disk \
	  -cdrom $(ISO_IMAGE) -boot d -vga $(QEMU_VGA) -display $(QEMU_DISPLAY) $(QEMU_X86_DEVICES)

.PHONY: run-floppy
run-floppy: $(BOOTFLOPPY) $(ISO_IMAGE) os.img
	$(QEMU) $(QEMU_X86_BASE) -drive file=os.img,format=raw,index=0,media=disk \
	  -fda $(BOOTFLOPPY) -cdrom $(ISO_IMAGE) -boot a -vga $(QEMU_VGA) -display $(QEMU_DISPLAY) $(QEMU_X86_DEVICES)

# --------------------------------------------------------------------------
# Compiler flags and generic rules
# --------------------------------------------------------------------------
NASM_FORMAT := elf32
LD_FORMAT := elf_i386
LDFLAGS := -m $(LD_FORMAT)

CFLAGS := -DSTARTUP_TRACE=$(STARTUP_TRACE) -DSTARTUP_PROFILE=$(STARTUP_PROFILE) \
          -O2 -m32 -ffreestanding -fno-leading-underscore -fno-pie \
          -mno-stack-arg-probe -mno-sse -mno-sse2 -mno-mmx \
          -DDEBUG_SUBSYSTEMS=$(DEBUG_SUBSYSTEMS) -DNO_AUDIO_DEBUG=$(NO_AUDIO_DEBUG) \
          $(if $(filter 1,$(ENABLE_OOBE)),-DENABLE_OOBE=1) \
          $(if $(filter 1,$(DEV_BUILD)),-DNIXEL_DEV_BUILD=1) -Isrc/include -I$(X86_ARCH_DIR)
NASMFLAGS := -f $(NASM_FORMAT) -DSTARTUP_TRACE=$(STARTUP_TRACE)

%.o: %.c $(X86_MK)
	$(CC) $(CFLAGS) -c $< -o $@

%.o: %.asm $(X86_MK)
	$(NASM) $(NASMFLAGS) $< -o $@

# $(call x86-link-app,<temp elf>,<ld arguments>)
# Link a user app at its load address, flatten it to $@, drop the temp ELF.
define x86-link-app
	$(LD) $(LDFLAGS) $(2) -o $(1)
	$(OBJCOPY) -O binary --remove-section=.bss --remove-section=.reloc $(1) $@
	$(PYTHON) -c "from pathlib import Path; Path('$(1)').unlink(missing_ok=True)"
endef

# --------------------------------------------------------------------------
# Kernel
# --------------------------------------------------------------------------
X86_ARCH_C := $(X86_ARCH_DIR)/idt.c $(X86_ARCH_DIR)/irq.c $(X86_ARCH_DIR)/paging.c \
              $(X86_ARCH_DIR)/arch_i386.c $(X86_ARCH_DIR)/arch_fpu.c $(X86_ARCH_DIR)/timer.c
X86_ARCH_ASM := $(X86_ARCH_DIR)/kernel_entry.asm $(X86_ARCH_DIR)/idt_asm.asm \
                $(X86_ARCH_DIR)/task_switch.asm $(X86_ARCH_DIR)/gdt_asm.asm

KERNEL_CORE_C := \
  src/kernel/memory.c src/kernel/users.c src/kernel/startup_trace.c src/kernel/main.c \
  src/system/shell/commands.c src/system/shell/network_commands.c src/system/shell/wifi_commands.c \
  src/system/shell/service_commands.c \
  src/system/init/main.c \
  src/system/graphics/wm/wm.c src/system/graphics/wm/presentation.c \
  src/system/graphics/widgets.c src/system/graphics/text_layout.c \
  src/system/graphics/settings/settings.c src/system/graphics/session.c \
  src/system/graphics/installer/installer.c src/system/i18n/i18n.c \
  src/system/services/input/input.c src/system/services/audio/system_sound.c \
  src/system/services/audio/mixer.c src/system/services/servicemgr/servicemgr.c \
  src/system/loader/app_loader.c \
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

IWLEGACY_DIR := src/kernel/net/wireless/intel/iwlegacy
IWLEGACY_STATION := $(IWLEGACY_DIR)/station.c $(wildcard $(IWLEGACY_DIR)/station/*.c)
IWLEGACY_NATIVE := $(addprefix $(IWLEGACY_DIR)/,3945.c firmware.c eeprom.c bsm.c rx.c session.c \
                   command.c scan.c power.c tx.c bss.c rsn.c)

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
  $(IWLEGACY_DIR)/iwlegacy.c $(IWLEGACY_DIR)/3945.c $(IWLEGACY_DIR)/firmware.c \
  $(IWLEGACY_DIR)/eeprom.c $(IWLEGACY_DIR)/bsm.c $(IWLEGACY_DIR)/rx.c \
  $(IWLEGACY_DIR)/session.c $(IWLEGACY_DIR)/device.c $(IWLEGACY_DIR)/command.c \
  $(IWLEGACY_DIR)/scan.c $(IWLEGACY_DIR)/power.c $(IWLEGACY_DIR)/tx.c \
  $(IWLEGACY_DIR)/station.c $(IWLEGACY_DIR)/bss.c $(IWLEGACY_DIR)/rsn.c \
  $(IWLEGACY_DIR)/pci_power.c $(wildcard $(IWLEGACY_DIR)/station/*.c) \
  src/kernel/drivers/serial.c src/kernel/drivers/floppy.c \
  src/kernel/drivers/sb16_driver.c src/kernel/drivers/hda.c src/kernel/drivers/pc_speaker.c \
  src/kernel/drivers/power.c src/kernel/drivers/acpi.c \
  src/kernel/drivers/ps2.c src/kernel/drivers/rtc.c \
  src/kernel/drivers/usb/uhci.c src/kernel/drivers/usb/ehci_handoff.c \
  src/kernel/drivers/usb/ehci.c \
  src/kernel/drivers/usb/uvc.c src/kernel/drivers/usb/uvc_proto.c \
  src/kernel/drivers/nvme.c src/kernel/drivers/ahci.c \
  src/kernel/drivers/tpm.c

LDSCRIPT := $(X86_ARCH_DIR)/kernel-pc.ld
KERNEL_C := $(KERNEL_CORE_C) $(BOARD_C_PC) $(X86_ARCH_C)
KERNEL_OBJ := $(X86_ARCH_ASM:.asm=.o) $(KERNEL_C:.c=.o)
KERNEL_HEADERS := src/kernel/startup_trace.h src/kernel/task.h src/kernel/scheduler.h \
                  src/kernel/mutex.h src/kernel/sched_policy.h src/kernel/sched_wide.h \
                  src/kernel/mm.h src/kernel/arch/arch.h $(X86_ARCH_DIR)/arch_fpu.h \
                  $(X86_ARCH_DIR)/paging.h $(X86_ARCH_DIR)/idt.h $(X86_ARCH_DIR)/irq.h
$(KERNEL_C:.c=.o): CFLAGS += -DNIXEL_KERNEL=1 -Isrc/kernel
$(KERNEL_OBJ): $(KERNEL_HEADERS)

# Wi-Fi security: reuse wolfCrypt SHA-1/HMAC/PBKDF2 with a kernel-only,
# allocation-free config. Separate objects keep the TLS client's settings and
# allocator out of the kernel.
WIFI_SECURITY_DIR := src/kernel/net/wireless/security
WIFI_CRYPTO_VENDOR := src/system/libraries/tls/vendor/wolfssl
WIFI_SECURITY_OBJ := $(addprefix $(WIFI_SECURITY_DIR)/,wpa2.o ccmp.o handshake.o)
WIFI_CRYPTO_OBJECTS := $(addprefix $(WIFI_SECURITY_DIR)/wolf_,$(addsuffix .o,sha sha256 hmac hash pwdbased aes))
WIFI_CRYPTO_FLAGS := -U__unix__ -U__linux__ -DWOLFSSL_USER_SETTINGS -I$(WIFI_SECURITY_DIR) -Isrc/system/libraries/tls/compat -I$(WIFI_CRYPTO_VENDOR) -fno-builtin -fno-stack-protector
KERNEL_OBJ += $(WIFI_SECURITY_OBJ) $(WIFI_CRYPTO_OBJECTS)
# The kernel favours size. (Entropy objects below are linked separately.)
$(KERNEL_OBJ): CFLAGS += -Os

$(WIFI_SECURITY_OBJ): CFLAGS += $(WIFI_CRYPTO_FLAGS)
$(WIFI_SECURITY_DIR)/wpa2.o: $(WIFI_SECURITY_DIR)/wpa2.c $(WIFI_SECURITY_DIR)/wpa2.h $(WIFI_SECURITY_DIR)/user_settings.h
$(WIFI_SECURITY_DIR)/ccmp.o: $(WIFI_SECURITY_DIR)/ccmp.c $(WIFI_SECURITY_DIR)/ccmp.h $(WIFI_SECURITY_DIR)/wpa2.h $(WIFI_SECURITY_DIR)/user_settings.h
$(WIFI_SECURITY_DIR)/handshake.o: $(WIFI_SECURITY_DIR)/handshake.c $(WIFI_SECURITY_DIR)/handshake.h $(WIFI_SECURITY_DIR)/ccmp.h $(WIFI_SECURITY_DIR)/wpa2.h $(WIFI_SECURITY_DIR)/user_settings.h
$(WIFI_SECURITY_DIR)/%.o: $(WIFI_SECURITY_DIR)/%.c
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@
$(WIFI_CRYPTO_OBJECTS): $(WIFI_SECURITY_DIR)/user_settings.h $(X86_MK)
$(WIFI_SECURITY_DIR)/wolf_%.o: $(WIFI_CRYPTO_VENDOR)/wolfcrypt/src/%.c
	$(CC) $(CFLAGS) $(WIFI_CRYPTO_FLAGS) -MMD -MP -c $< -o $@
-include $(WIFI_SECURITY_OBJ:.o=.d) $(WIFI_CRYPTO_OBJECTS:.o=.d)

# Account hashing shares the allocation-free wolfCrypt configuration.
src/kernel/users.o: CFLAGS += $(WIFI_CRYPTO_FLAGS)

# Kernel entropy. Upstream timing-noise collection MUST be built without optimization.
JITTER_DIR := src/kernel/crypto/vendor/jitterentropy
JITTER_C := $(wildcard $(JITTER_DIR)/src/*.c)
ENTROPY_OBJ := src/kernel/crypto/entropy.o src/kernel/crypto/entropy-platform.o src/kernel/crypto/div64.o $(JITTER_C:.c=.o)
$(JITTER_C:.c=.o): CFLAGS += -O0 -fwrapv -DJENT_NIXEL -Isrc/kernel/crypto -I$(JITTER_DIR)
src/kernel/crypto/entropy.o: CFLAGS += -DJENT_NIXEL -Isrc/kernel/crypto -I$(JITTER_DIR)
$(ENTROPY_OBJ): src/kernel/crypto/entropy.h src/kernel/crypto/jitterentropy-platform.h $(JITTER_DIR)/jitterentropy.h $(wildcard $(JITTER_DIR)/src/*.h)
src/kernel/crypto/div64.o: src/system/libraries/tls/div64.c
	$(CC) $(CFLAGS) -c $< -o $@

src/kernel/kernel.bin: $(X86_MK) $(LDSCRIPT) $(KERNEL_OBJ) $(ENTROPY_OBJ)
	$(LD) $(LDFLAGS) -T $(LDSCRIPT) $(filter %.o,$^) -o src/kernel/kernel.tmp
	$(OBJCOPY) -O binary --remove-section=.bss --remove-section=.reloc src/kernel/kernel.tmp $@
ifeq ($(STARTUP_TRACE),1)
	$(PYTHON) -c "from pathlib import Path; Path('src/kernel/kernel.trace.elf').write_bytes(Path('src/kernel/kernel.tmp').read_bytes())"
endif
	$(PYTHON) -c "from pathlib import Path; Path('src/kernel/kernel.tmp').unlink(missing_ok=True)"

# --------------------------------------------------------------------------
# Bootloader and disk images
# --------------------------------------------------------------------------
src/boot.bin: $(X86_MK) src/boot/boot.asm
	$(NASM) -f bin src/boot/boot.asm -o $@

src/boot_cd.bin: $(X86_MK) src/boot/boot_cd.asm
	$(NASM) -f bin src/boot/boot_cd.asm -o $@

src/floppy_boot.bin: $(X86_MK) src/boot/floppy_boot.asm
	$(NASM) -f bin src/boot/floppy_boot.asm -o $@

src/floppy_stage2.bin: $(X86_MK) src/boot/floppy_stage2.asm
	$(NASM) -f bin src/boot/floppy_stage2.asm -o $@

.PHONY: bootfloppy floppy
bootfloppy floppy: $(BOOTFLOPPY)

$(BOOTFLOPPY): $(X86_MK) src/floppy_boot.bin src/floppy_stage2.bin tools/mkfloppy.py
	$(PYTHON) tools/mkfloppy.py --boot src/floppy_boot.bin --stage2 src/floppy_stage2.bin --output $@

src/boot_stage2.bin: $(X86_MK) .boot-config src/boot/boot_stage2.asm src/kernel/kernel.bin tools/build_boot_stage2.py tools/disk_layout.py
	$(PYTHON) tools/build_boot_stage2.py --nasm "$(NASM)" --boot-timeout $(BOOT_TIMEOUT) --bootargs="$(BOOTARGS)"

RESOURCE_AUDIO := $(shell $(PYTHON) -c "from pathlib import Path; print(' '.join(p.as_posix() for p in Path('resources').rglob('*') if p.is_file() and p.suffix.lower() in {'.mid', '.midi', '.wav', '.mp3'}))")
# Include directories so adding/removing nested firmware also rebuilds the image.
FIRMWARE_INPUTS := $(shell $(PYTHON) -c "from pathlib import Path; print(' '.join(p.as_posix() for p in Path('firmware').rglob('*')))")
DOOM_WADS := $(wildcard doom1.wad doom.wad doom2.wad)
IMAGE_RESOURCES := $(addprefix resources/,chess.bmp twoballs.bmp purpleaero.bmp firstlight.bmp opsec.bmp) \
                   $(wildcard resources/sdk/*) src/sdk/nixel.h src/sdk/components.h resources
IMAGE_TOOLS := mkext4.py tools/disk_layout.py tools/ext4_builder.py

# .gui-config forces a rebuild when switching between GUI and text-only packaging.
os.img: .gui-config firmware $(FIRMWARE_INPUTS) $(DOOM_WADS) $(RESOURCE_AUDIO) $(IMAGE_RESOURCES) \
        $(X86_MK) src/boot.bin src/boot_stage2.bin src/kernel/kernel.bin $(APP_BINS) $(wildcard *_arm.bin) $(IMAGE_TOOLS)
	$(PYTHON) mkext4.py os.img.new $(if $(filter 1,$(NOGUI)),-nogui,) --locale "$(LOCALE)"
	$(PYTHON) -c "from pathlib import Path; Path('os.img.new').replace('os.img')"
	$(MAKE) clean-build

.PHONY: installer installer-cd iso
installer: installer.img

installer.img: $(X86_MK) os.img $(IMAGE_TOOLS)
	$(MAKE) src/boot.bin src/boot_stage2.bin src/kernel/kernel.bin
	$(PYTHON) mkext4.py installer.img --installer --locale "$(LOCALE)"

installer-cd iso: $(ISO_IMAGE)

$(ISO_IMAGE): $(X86_MK) installer.img tools/mkiso.py
	$(MAKE) src/boot_cd.bin
	$(PYTHON) tools/mkiso.py --image installer.img --boot src/boot_cd.bin --output $@

# --------------------------------------------------------------------------
# User apps
# --------------------------------------------------------------------------
# Single-file apps: src/apps/<name>/main.c (+ extra objects listed below).
$(STANDARD_APPS:%=%.bin) $(PACKAGE_APPS:%=%.bin): %.bin: $(X86_MK) $(APP_CRT0) src/apps/%/main.o $(APP_RUNTIME)
	$(call x86-link-app,src/apps/$*/$*.tmp,$(APP_LOAD) $(filter %.o,$^))

src/apps/chess/piece_assets.h: src/apps/chess/embed_assets.py $(wildcard src/apps/chess/assets/*.png)
	$(PYTHON) src/apps/chess/embed_assets.py $@
src/apps/chess/main.o: src/apps/chess/piece_assets.h
src/apps/chess/main.o src/apps/chess/engine.o: src/apps/chess/engine.h
chess.bin: src/apps/chess/engine.o

src/apps/sound/mp3.o: CFLAGS += -Isrc/apps/sound/compat
src/apps/sound/mp3.o: src/apps/sound/mp3.h src/apps/sound/upstream/minimp3.h src/apps/sound/compat/string.h src/apps/sound/compat/stdlib.h
src/apps/sound/main.o: src/apps/sound/mp3.h
sound.bin: src/apps/sound/mp3.o

src/apps/pkg/main.o: CFLAGS += -DPKG_REPO_HOST='"$(PKG_REPO)"' -DPKG_REPO_BASE='"$(PKG_REPO_BASE)"'
src/apps/irc/main.o: src/system/user/sys_api.h src/system/user/window_api.h

# Syndig MIDI synthesizer.
SYNDIG_DIR := src/apps/syndig
SYNDIG_C := $(addprefix $(SYNDIG_DIR)/,main.c midi_file.c instruments.c opl.c \
              compat/runtime.c compat/div64.c) \
            $(addprefix $(SYNDIG_DIR)/upstream/,buffer.c channel.c compressor.c envelope.c \
              hertz.c lane.c midi.c oscillator.c polyphony.c)
SYNDIG_OBJ := $(APP_CRT0) $(SYNDIG_C:.c=.o) $(APP_RUNTIME)
SYNDIG_HEADERS := $(wildcard $(SYNDIG_DIR)/*.h $(SYNDIG_DIR)/compat/*.h $(SYNDIG_DIR)/upstream/*.h)
$(SYNDIG_C:.c=.o): $(SYNDIG_HEADERS)
$(SYNDIG_DIR)/main.o: src/system/graphics/wm/theme.h
syndig.bin: $(X86_MK) $(SYNDIG_OBJ)
	$(call x86-link-app,$(SYNDIG_DIR)/syndig.tmp,--omagic $(APP_LOAD) $(filter %.o,$^))

# Nixplorer web browser.
NIXPLORER_DIR := src/apps/nixplorer
BROWSER_C := $(NIXPLORER_DIR)/browser/main.c \
             $(addprefix $(NIXPLORER_DIR)/engine/,net/http.c net/response.c net/url.c \
               platform/tls.c platform/tls_heap.c platform/tcp.c parser/html.c font/font.c \
               dom/document.c style/style.c style/selectors.c layout/box.c layout/flex.c \
               layout/grid.c parser/css_grid.c parser/css_color.c)
BROWSER_OBJ := $(APP_CRT0) $(NIXPLORER_DIR)/engine/platform/trust.o $(BROWSER_C:.c=.o) $(APP_RUNTIME)
BROWSER_HEADERS := $(wildcard $(NIXPLORER_DIR)/engine/*/*.h)
$(BROWSER_C:.c=.o): $(BROWSER_HEADERS) src/system/libraries/tls/tls.h src/system/user/sys_api.h
$(NIXPLORER_DIR)/engine/parser/html.o: $(NIXPLORER_DIR)/engine/parser/entities.inc
$(NIXPLORER_DIR)/engine/parser/css_color.o: $(NIXPLORER_DIR)/engine/parser/colors.inc
src/system/graphics/image/png.o: $(NIXPLORER_DIR)/engine/paint/png.c $(NIXPLORER_DIR)/engine/paint/png.h
$(NIXPLORER_DIR)/engine/platform/trust.o: $(NIXPLORER_DIR)/engine/platform/trust.S $(NIXPLORER_DIR)/engine/platform/certificates/ca-bundle.pem
	$(CC) $(CFLAGS) -c $< -o $@

browser.bin: $(X86_MK) $(NIXPLORER_DIR)/browser/app.ld $(BROWSER_OBJ) src/system/libraries/tls/libnixeltls.a
	$(call x86-link-app,$(NIXPLORER_DIR)/browser/browser.tmp,--omagic -T $(NIXPLORER_DIR)/browser/app.ld $(filter %.o,$^) src/system/libraries/tls/libnixeltls.a)

# Mail client (reuses the browser's network, TLS and HTML engine).
MAIL_OBJ := $(APP_CRT0) src/apps/mail/discovery.o $(NIXPLORER_DIR)/engine/net/response.o src/apps/mail/main.o src/apps/mail/mail.o src/apps/mail/render.o \
 $(NIXPLORER_DIR)/engine/platform/tls.o $(NIXPLORER_DIR)/engine/platform/tls_heap.o \
 $(NIXPLORER_DIR)/engine/platform/trust.o $(NIXPLORER_DIR)/engine/parser/html.o \
 $(NIXPLORER_DIR)/engine/dom/document.o $(NIXPLORER_DIR)/engine/font/font.o $(APP_RUNTIME)
src/apps/mail/main.o: src/apps/mail/discovery.h src/apps/mail/mail.h src/apps/mail/render.h $(BROWSER_HEADERS) src/system/user/sys_api.h src/system/graphics/wm/theme.h
src/apps/mail/render.o: src/apps/mail/render.h src/apps/mail/mail.h $(BROWSER_HEADERS)
src/apps/mail/discovery.o: src/apps/mail/discovery.h src/apps/mail/mail.h
src/apps/mail/mail.o: src/apps/mail/mail.h
mail.bin: $(X86_MK) $(NIXPLORER_DIR)/browser/app.ld $(MAIL_OBJ) src/system/libraries/tls/libnixeltls.a
	$(call x86-link-app,src/apps/mail/mail.tmp,--omagic -T $(NIXPLORER_DIR)/browser/app.ld $(filter %.o,$^) src/system/libraries/tls/libnixeltls.a)

# QuarkServe HTTP server.
QUARK_DIR := src/apps/qksrv
QUARK_C := $(addprefix $(QUARK_DIR)/,main.c config.c requestbuilder.c 404.c logger.c dirlisting.c)
QUARK_OBJ := $(APP_CRT0) $(QUARK_C:.c=.o) $(APP_RUNTIME)
$(QUARK_C:.c=.o): $(QUARK_DIR)/quark.h $(QUARK_DIR)/logger.h $(QUARK_DIR)/dirlisting.h
qksrv.bin: $(X86_MK) $(QUARK_OBJ)
	$(call x86-link-app,$(QUARK_DIR)/qksrv.tmp,--omagic $(APP_LOAD) $(filter %.o,$^))

# QuarkFTP server.
FTP_DIR := src/apps/qkftp
FTP_C := $(FTP_DIR)/main.c $(FTP_DIR)/commands.c
FTP_OBJ := $(APP_CRT0) $(FTP_C:.c=.o) $(APP_RUNTIME)
$(FTP_C:.c=.o): $(FTP_DIR)/ftp.h
qkftp.bin: $(X86_MK) $(FTP_OBJ)
	$(call x86-link-app,$(FTP_DIR)/qkftp.tmp,--omagic $(APP_LOAD) $(filter %.o,$^))

# OpenGL demos. The GL/GLU/GLUT implementation and the math live in the
# system libraries libnixelgl and libnixelm; public GL headers are in
# src/include/GL (already on the global include path).
GL_APP_LIBS := src/system/libraries/gl/libnixelgl.a src/system/libraries/m/libnixelm.a

# glcube: just the app (main + entry).
GLCUBE_DIR := src/apps/glcube
GLCUBE_OBJ := $(APP_CRT0) $(GLCUBE_DIR)/main.o $(APP_RUNTIME)
$(GLCUBE_DIR)/main.o: CFLAGS += -fno-builtin -fno-stack-protector
$(GLCUBE_DIR)/main.o: src/include/GL/gl.h src/include/GL/glut.h $(GLCUBE_DIR)/texture_data.h
glcube.bin: $(X86_MK) $(GLCUBE_DIR)/app.ld $(GLCUBE_OBJ) $(GL_APP_LIBS)
	$(call x86-link-app,$(GLCUBE_DIR)/glcube.tmp,--omagic -T $(GLCUBE_DIR)/app.ld -e _start $(filter %.o,$^) $(GL_APP_LIBS))

# glscene: a lit, fogged brick-floor scene with a textured gluSphere.
# main.c also uses the math library directly.
GLSCENE_DIR := src/apps/glscene
GLSCENE_OBJ := $(APP_CRT0) $(GLSCENE_DIR)/main.o $(APP_RUNTIME)
$(GLSCENE_DIR)/main.o: CFLAGS += -Isrc/system/libraries/m -fno-builtin -fno-stack-protector
$(GLSCENE_DIR)/main.o: src/include/GL/gl.h src/include/GL/glut.h $(GLSCENE_DIR)/boing_data.h $(GLSCENE_DIR)/brick_data.h
glscene.bin: $(X86_MK) $(GLSCENE_DIR)/app.ld $(GLSCENE_OBJ) $(GL_APP_LIBS)
	$(call x86-link-app,$(GLSCENE_DIR)/glscene.tmp,--omagic -T $(GLSCENE_DIR)/app.ld -e _start $(filter %.o,$^) $(GL_APP_LIBS))

# Doom (doomgeneric port).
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
doom.bin: $(X86_MK) $(DOOM_OBJ)
	$(call x86-link-app,$(DOOM_DIR)/doom.tmp,--omagic $(APP_LOAD) $(filter %.o,$^))

.PHONY: doom-data
doom-data:
	$(PYTHON) tools/fetch_doom_shareware.py

# fastfetch has its own Makefile.
.PHONY: fastfetch.bin
fastfetch.bin: src/include/os_version.h
	$(MAKE) -C src/apps/fastfetch CC="$(CC)" LD="$(LD)" OBJCOPY="$(OBJCOPY)" NASM="$(NASM)" PYTHON="$(PYTHON)"
	$(PYTHON) -c "from pathlib import Path; Path('fastfetch.bin').write_bytes(Path('src/apps/fastfetch/fastfetch.bin').read_bytes())"

# On-device SDK: native C subset compiler, visual designer and app runtime.
SDK_HEADERS := $(addprefix src/sdk/,ui.h image.h compiler.h design.h editor.h components.h objects.h project.h)
src/apps/ncc/main.o src/apps/designer/main.o src/apps/sdkhost/main.o src/sdk/ui.o src/sdk/compiler.o src/sdk/design.o src/sdk/editor.o src/sdk/objects.o src/sdk/project.o: $(SDK_HEADERS)
src/sdk/ui.o src/sdk/objects.o src/apps/sdkhost/main.o: src/system/user/sys_api.h src/system/user/window_api.h src/system/graphics/wm/theme.h
ncc.bin: src/sdk/compiler.o src/sdk/design.o src/sdk/project.o
designer.bin: src/sdk/ui.o src/sdk/compiler.o src/sdk/design.o src/sdk/editor.o src/sdk/project.o
sdkhost.bin: $(X86_MK) src/sdk/app.ld $(APP_CRT0) src/apps/sdkhost/main.o src/sdk/ui.o src/sdk/objects.o $(APP_RUNTIME)
	$(call x86-link-app,src/apps/sdkhost/sdkhost.tmp,-T src/sdk/app.ld $(filter %.o,$^))

.PHONY: sdk
sdk: ncc.bin designer.bin sdkhost.bin

# Reusable user-space TLS, math and OpenGL libraries; apps opt in by linking them.
ifeq ($(ARCH),i386)
include src/system/libraries/tls/tls.mk
include src/system/libraries/m/m.mk
include src/system/libraries/gl/gl.mk
endif

# --------------------------------------------------------------------------
# Header dependencies. The generic C rule does not track included headers,
# so they are listed by hand.
# --------------------------------------------------------------------------
# Generated headers.
src/system/shell/commands.o src/system/graphics/wm/start.o: src/include/os_version.h
src/system/i18n/i18n.o: src/include/locale_data.h src/include/i18n_ids.h
src/system/graphics/installer/installer.o: src/include/i18n_ids.h

# Public ABI headers affect every application, including compatibility wrappers.
$(KERNEL_C:.c=.o) $(STANDARD_APPS:%=src/apps/%/main.o) $(PACKAGE_APPS:%=src/apps/%/main.o) $(BROWSER_OBJ) $(SYNDIG_OBJ) $(QUARK_OBJ) $(FTP_OBJ) $(DOOM_OBJ): src/system/user/sys_api.h
$(KERNEL_C:.c=.o): src/kernel/drivers/pci.h src/kernel/drivers/delay.h \
                   src/kernel/hal/net.h src/kernel/hal/net_types.h src/kernel/hal/video.h \
                   src/kernel/fs.h src/kernel/users.h src/kernel/types.h src/kernel/drivers/display.h

# Core kernel.
src/kernel/syscall.o: src/kernel/syscall_policy.h src/kernel/users.h
$(X86_ARCH_DIR)/paging.o src/kernel/syscall.o: $(X86_ARCH_DIR)/paging.h src/kernel/mm.h src/system/user/sys_api.h
src/kernel/main.o src/system/init/main.o: src/system/init/nixinit.h
src/apps/doom/compat/libc.o: src/system/user/sys_api.h

# Audio.
src/kernel/hal/audio.o src/kernel/drivers/hda.o src/kernel/drivers/sb16_driver.o src/kernel/syscall.o src/system/services/audio/system_sound.o: .audio-debug-config src/kernel/drivers/serial.h
src/kernel/drivers/hda.o: src/kernel/drivers/hda.h src/kernel/hal/audio.h
src/kernel/hal/audio.o: src/kernel/drivers/hda.h
src/system/services/audio/mixer.o src/system/services/audio/system_sound.o src/kernel/main.o src/kernel/syscall.o src/system/graphics/wm/wm.o src/system/graphics/settings/settings.o: src/system/services/audio/mixer.h src/system/user/audio_api.h
src/kernel/hal/audio.o src/kernel/drivers/hda.o src/kernel/drivers/pc_speaker.o src/system/services/audio/mixer.o: src/kernel/hal/audio.h

# Wired networking.
src/kernel/net/broadcom/b44.o: src/kernel/net/broadcom/b44.h src/kernel/net/broadcom/b44_regs.h src/kernel/hal/net_types.h
src/kernel/hal/net.o: src/kernel/net/broadcom/b44.h
src/kernel/net/broadcom/tg3.o: src/kernel/net/broadcom/tg3_regs.h
src/kernel/net/broadcom/tg3.o src/kernel/net/phys/broadcom.o: src/kernel/net/phys/broadcom.h
src/kernel/net/amd/pcnet.o: src/kernel/net/amd/pcnet.h
src/kernel/net/intel/e1000.o: src/kernel/net/intel/e1000.h
$(X86_ARCH_DIR)/irq.o $(X86_ARCH_DIR)/idt.o src/kernel/hal/net.o src/kernel/net/intel/e1000.o src/kernel/net/amd/pcnet.o: $(X86_ARCH_DIR)/irq.h
src/kernel/net/realtek/r8169.o src/kernel/net/broadcom/b44.o src/kernel/net/broadcom/tg3.o: $(X86_ARCH_DIR)/irq.h
src/kernel/net/realtek/r8169.o: src/kernel/net/realtek/r8169.h
src/kernel/net/broadcom/tg3.o: src/kernel/net/broadcom/tg3.h
src/kernel/hal/net.o: src/kernel/net/amd/pcnet.h src/kernel/net/intel/e1000.h src/kernel/net/broadcom/tg3.h src/kernel/net/realtek/r8169.h
src/kernel/net/dhcp.o: src/kernel/net/dhcp.h src/kernel/net/udp.h src/kernel/net/ipv4.h
src/kernel/net/ipv4.o src/kernel/hal/net.o: src/kernel/net/ipv4.h src/kernel/net/dhcp.h

# Wireless.
src/kernel/net/wireless/ieee80211.o: src/kernel/net/wireless/ieee80211.h
src/kernel/net/wireless/broadcom/b43/b43.o src/kernel/net/wireless/broadcom/b43/b43_firmware.o src/kernel/net/wireless/broadcom/b43/b43_boot.o src/kernel/hal/wifi.o: src/kernel/net/wireless/broadcom/b43/b43.h
src/kernel/net/wireless/broadcom/b43/b43_boot.o: src/kernel/net/wireless/broadcom/b43/b43_boot.h
src/system/shell/commands.o: src/kernel/hal/wifi.h src/kernel/net/wireless/broadcom/b43/b43.h
src/kernel/hal/wifi.o src/system/graphics/settings/settings.o src/system/graphics/wm/wm.o: src/kernel/hal/wifi.h
src/kernel/hal/wifi.o: src/kernel/crypto/entropy.h
$(IWLEGACY_DIR)/iwlegacy.o $(IWLEGACY_DIR)/device.o $(IWLEGACY_DIR)/pci_power.o $(IWLEGACY_STATION:.c=.o) $(IWLEGACY_NATIVE:.c=.o): \
  $(addprefix $(IWLEGACY_DIR)/,station/private.h bss.h iwlegacy.h internal.h csr.h prph.h rx.h session.h fh.h command.h scan.h station.h tx.h)
$(IWLEGACY_DIR)/iwlegacy.o $(IWLEGACY_DIR)/device.o: src/kernel/mm.h
src/kernel/hal/net.o src/kernel/hal/wifi.o src/system/shell/commands.o src/system/graphics/settings/settings.o src/system/graphics/wm/wm.o: $(IWLEGACY_DIR)/iwlegacy.h $(IWLEGACY_DIR)/scan.h $(IWLEGACY_DIR)/station.h
src/kernel/hal/wifi.o src/system/shell/commands.o src/system/graphics/settings/settings.o src/system/graphics/wm/wm.o: $(IWLEGACY_DIR)/scan.h $(IWLEGACY_DIR)/command.h $(IWLEGACY_DIR)/rx.h
src/system/shell/commands.o src/system/shell/wifi_commands.o: src/system/shell/wifi_commands.h
src/system/shell/wifi_commands.o: src/kernel/hal/wifi.h src/kernel/net/wireless/broadcom/b43/b43.h $(IWLEGACY_DIR)/iwlegacy.h $(IWLEGACY_DIR)/scan.h

# Display.
src/kernel/hal/video.o src/kernel/drivers/display/vga.o src/kernel/drivers/display/qemu.o: src/kernel/drivers/display/video_drivers.h
src/kernel/drivers/display/virtio_gpu.o: src/kernel/drivers/display/video_drivers.h
src/kernel/drivers/display/intel_gma.o: src/kernel/drivers/display/video_drivers.h src/kernel/hal/video.h src/kernel/drivers/pci.h
src/kernel/drivers/display/intel_gma.o src/kernel/drivers/display/i915/i915.o: src/kernel/drivers/display/i915/i915.h src/kernel/drivers/display/i915/i915_regs.h

# USB.
src/kernel/drivers/usb/uvc.o src/kernel/drivers/usb/uvc_proto.o src/kernel/drivers/usb/ehci.o: src/kernel/drivers/usb/uvc.h src/kernel/drivers/usb/uvc_proto.h src/kernel/drivers/usb/ehci.h

# Graphics, settings and shared UI palette.
src/system/graphics/settings/settings.o: src/system/graphics/settings/settings.h src/kernel/hal/video.h src/kernel/hal/net.h src/kernel/hal/audio.h src/system/graphics/wm/theme.h
src/system/graphics/wm/start.o src/system/graphics/wm/wm.o: src/system/graphics/settings/settings.h src/system/graphics/wm/start.h
src/system/graphics/dialog/shutdown.o src/system/graphics/session.o src/system/graphics/wm/start.o: src/system/graphics/dialog/shutdown.h
src/kernel/drivers/display/font.o src/kernel/drivers/power.o src/system/graphics/fonts/univers85ebo_16.o src/system/graphics/widgets.o src/system/graphics/wm/wm.o src/system/graphics/wm/presentation.o src/system/graphics/text_layout.o: src/system/graphics/text_layout.h src/kernel/drivers/display/font.h
src/system/graphics/terminal/terminal.o: src/system/graphics/wm/theme.h
src/kernel/login.o src/apps/notepad/main.o src/apps/viewer/viewer.o src/apps/calc/main.o src/apps/mines/main.o src/apps/hexview/main.o src/apps/files/main.o src/apps/floppy_debug/main.o src/system/graphics/dialog/shutdown.o src/apps/sound/main.o src/apps/chess/main.o src/apps/irc/main.o src/apps/oobe/main.o src/apps/sysdiag/main.o src/apps/nixplorer/browser/main.o: src/system/graphics/wm/theme.h
