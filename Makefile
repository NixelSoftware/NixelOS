# NixelOS build entry point.
#
#   make                         x86 disk image (os.img)
#   make run                     build and boot os.img in QEMU
#   make ARCH=arm [BOARD=virt]   ARM kernel for a board (see mk/boards/)
#   make help                    list the common targets and knobs
#
# Layout:
#   Makefile          configuration, host toolchain, shared generated files
#   mk/x86.mk         i386 kernel, bootloader, x86 apps, os.img, QEMU
#   mk/arm.mk         ARM kernel (shared parts) and ARM apps
#   mk/boards/*.mk    one file per ARM board
#   mk/tests.mk       host-side and QEMU test targets

.DEFAULT_GOAL := all

# --------------------------------------------------------------------------
# Tools
# --------------------------------------------------------------------------
PYTHON ?= python3
NASM ?= nasm
CC ?= gcc
LD ?= ld
AR ?= ar
OBJCOPY ?= objcopy
QEMU ?= qemu-system-i386

UNAME_S := $(shell uname -s)

# QEMU's SDL window (every x86 and ARM run target): some X servers reject SDL's GLX context (X_GLXCreateContext BadValue) even
# with gl=off; creating it through EGL avoids that. Override with =0.
export SDL_VIDEO_X11_FORCE_EGL ?= 1

ifeq ($(OS),Windows_NT)
  ifeq ($(origin PYTHON),file)
    PYTHON := python
  endif
endif

# Windows and macOS have no i386 ELF host toolchain; use the i686-elf cross
# tools unless the caller picked something explicitly.
ifneq ($(filter Windows_NT Darwin,$(OS) $(UNAME_S)),)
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

# --------------------------------------------------------------------------
# Build knobs
# --------------------------------------------------------------------------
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
PKG_REPO ?= pkg.nixelos.org
PKG_REPO_BASE ?= /repo

ARCH ?= i386
BOARD ?= pc

# Boolean knobs must be 0 or 1.
BOOL_KNOBS := NOGUI ENABLE_OOBE DEBUG_SUBSYSTEMS NO_AUDIO_DEBUG STARTUP_TRACE FULL ARM_UI_TOUCH
$(foreach v,$(BOOL_KNOBS),$(if $(filter-out 0 1,$($(v))),$(error $(v) must be 0 or 1)))
ifneq ($(filter-out 0 1 2 3,$(STARTUP_PROFILE)),)
  $(error STARTUP_PROFILE must be 0, 1, 2 or 3)
endif

# --------------------------------------------------------------------------
# Architecture / board selection
# --------------------------------------------------------------------------
ARM_BOARDS := $(sort $(patsubst mk/boards/%.mk,%,$(wildcard mk/boards/*.mk)))

ifeq ($(ARCH),i386)
  ifneq ($(BOARD),pc)
    $(error BOARD=$(BOARD) is not implemented for ARCH=i386; only pc builds today)
  endif
else ifeq ($(ARCH),arm)
  ifeq ($(BOARD),pc)
    override BOARD := virt
  endif
  ifeq ($(filter $(BOARD),$(ARM_BOARDS)),)
    $(error BOARD=$(BOARD) is not supported for ARCH=arm; choose one of: $(ARM_BOARDS))
  endif
else
  $(error ARCH=$(ARCH) is not implemented; only i386 and arm build today)
endif

# --------------------------------------------------------------------------
# Files shared by every architecture
# --------------------------------------------------------------------------
.PHONY: all run clean clean-build help \
        FORCE_VERSION FORCE_LOCALE FORCE_AUDIO_DEBUG_CONFIG FORCE_IMAGE_CONFIG

ifeq ($(ARCH),arm)
all: arm-kernel
else
all: os.img
endif

src/include/os_version.h: FORCE_VERSION VERSION tools/generate_version.py
	$(PYTHON) tools/generate_version.py

LOCALE_FILES := resources/locale/en.lang $(wildcard resources/locale/$(LOCALE).lang)
src/include/locale_data.h src/include/i18n_ids.h: FORCE_LOCALE tools/build_locale.py $(LOCALE_FILES)
	$(PYTHON) tools/build_locale.py --locale $(LOCALE) --output src/include/locale_data.h --ids-output src/include/i18n_ids.h

# Stamp files: rewritten only when the value changes, so dependents rebuild
# exactly when the knob flips.
write-stamp = $(PYTHON) -c "from pathlib import Path; p=Path('$(1)'); value='$(2)'; p.write_text(value) if not p.exists() or p.read_text()!=value else None"

.audio-debug-config: FORCE_AUDIO_DEBUG_CONFIG
	$(call write-stamp,$@,$(NO_AUDIO_DEBUG)\n)
.boot-config: FORCE_IMAGE_CONFIG
	$(call write-stamp,$@,$(BOOT_TIMEOUT)|$(BOOTARGS))
.gui-config: FORCE_IMAGE_CONFIG
	$(call write-stamp,$@,$(NOGUI))

include mk/x86.mk
include mk/arm.mk
include mk/tests.mk

# --------------------------------------------------------------------------
# Packages
# --------------------------------------------------------------------------
PACKAGE_BINS := pkg.bin fastfetch.bin doom.bin chess.bin hexview.bin
PACKAGE_ARM_NAMES := pkg
PACKAGE_ARM_BINS := $(addsuffix _arm.bin,$(PACKAGE_ARM_NAMES))

.PHONY: packages packages-x86 packages-arm
packages: $(PACKAGE_BINS) $(PACKAGE_ARM_BINS)
	$(PYTHON) tools/build_packages.py

packages-x86: $(PACKAGE_BINS)
	$(PYTHON) tools/build_packages.py --arch x86

packages-arm: $(PACKAGE_ARM_BINS)
	$(PYTHON) tools/build_packages.py --arch arm

# --------------------------------------------------------------------------
# Cleaning
# --------------------------------------------------------------------------
# Intermediate objects only; runs automatically after every os.img build.
clean-build:
	$(PYTHON) -c "from pathlib import Path; pats=('*.o','*.tmp'); [p.unlink() for pat in pats for p in Path('.').rglob(pat) if p.is_file()]; [p.unlink(missing_ok=True) for p in [Path('src/boot.bin'),Path('src/boot_cd.bin'),Path('src/boot_stage2.bin'),Path('src/floppy_boot.bin'),Path('src/floppy_stage2.bin'),Path('src/kernel/kernel.bin')]+[Path(f'{a}.bin') for a in '$(STANDARD_APPS) chess hexview doom syndig browser fastfetch mail sdkhost glcube glscene'.split()]]"

# Everything generated, including ARM outputs.
clean: clean-build
	$(PYTHON) -c "import shutil; from pathlib import Path; shutil.rmtree('build', ignore_errors=True); shutil.rmtree('dist', ignore_errors=True); [Path(p).unlink(missing_ok=True) for p in 'os.img os.img.new installer.img $(ISO_IMAGE) installer-target.img $(BOOTFLOPPY) $(APP_BINS) $(ARM_APP_BINS) src/include/os_version.h src/include/locale_data.h src/include/i18n_ids.h src/apps/chess/piece_assets.h $(addprefix $(WIFI_SECURITY_DIR)/,wpa2.d ccmp.d handshake.d wolf_aes.d wolf_sha256.d)'.split()]"

help:
	@echo "Common targets:"
	@echo "  all (default)      os.img for ARCH=i386, arm-kernel for ARCH=arm"
	@echo "  run, run-3d        boot os.img in QEMU (x86)"
	@echo "  installer          build installer.img"
	@echo "  installer-cd       build a bootable El Torito installer CD"
	@echo "  bootfloppy         build the 1.44 MiB CD/HDD boot floppy"
	@echo "  run-iso            boot the installer CD with a blank target disk"
	@echo "  run-floppy         boot the floppy with the installer CD and os.img"
	@echo "  run-arm[-gui]      boot the ARM virt kernel in QEMU (ARCH=arm)"
	@echo "  arm-apps           build the *_arm.bin user apps"
	@echo "  packages[-x86|-arm], sdk, doom-data"
	@echo "  test-*             see mk/tests.mk"
	@echo "  clean-build, clean, clean-arm"
	@echo
	@echo "Knobs: ARCH=i386|arm  FULL=0|1  ARM_UI_TOUCH=0|1"
	@echo "       BOARD (ARCH=arm): $(ARM_BOARDS)"
	@echo "       NOGUI ENABLE_OOBE DEBUG_SUBSYSTEMS NO_AUDIO_DEBUG STARTUP_TRACE STARTUP_PROFILE"
	@echo "       LOCALE BOOT_TIMEOUT BOOTARGS QEMU_* (see mk/x86.mk)"
