# Test targets. Most build small host programs with $(CC) and run them;
# the *-qemu ones boot a real image. Included from the top-level Makefile.

TEST_TARGETS := test-virgl test-irc test-packages test-audio test-usb test-usb-native \
  test-uvc test-usb-handoff test-usb-reset test-usb-enumeration test-boot-layout \
  test-ext4 test-privileges test-b43 test-iwlegacy test-browser-https test-paging \
  test-wifi-crypto test-wifi-status test-mmio-paging test-entropy test-entropy-qemu \
  test-wifi-network test-mail test-mail-gui test-sdk test-accounts test-accounts-qemu \
  test-services-qemu
.PHONY: $(TEST_TARGETS)

# Tool overrides passed to the Python harnesses that build their own kernels.
TEST_TOOLCHAIN = CC="$(CC)" LD="$(LD)" NASM="$(NASM)" QEMU="$(QEMU)"

# --- Kernel / boot -----------------------------------------------------------
test-boot-layout:
	$(PYTHON) tools/tests/test_disk_layout.py

test-ext4:
	$(PYTHON) tools/tests/test_ext4.py

test-paging:
	$(TEST_TOOLCHAIN) $(PYTHON) tools/tests/test_paging.py

test-mmio-paging:
	$(TEST_TOOLCHAIN) $(PYTHON) tools/tests/test_mmio_paging.py

test-privileges:
	sh src/kernel/tests/run_privilege_tests.sh "$(PYTHON)"

test-entropy:
	CC="$(CC)" $(PYTHON) tools/tests/test_entropy.py

test-entropy-qemu:
	$(TEST_TOOLCHAIN) $(PYTHON) tools/tests/test_entropy_qemu.py

test-accounts:
	$(CC) -std=c99 -O2 -fno-builtin $(filter-out -Isrc/system/libraries/tls/compat,$(WIFI_CRYPTO_FLAGS)) src/kernel/tests/accounts_test.c $(WIFI_SECURITY_DIR)/wpa2.c $(addprefix $(WIFI_CRYPTO_VENDOR)/wolfcrypt/src/,$(addsuffix .c,sha sha256 hmac hash pwdbased aes)) -o /tmp/nixel-test-accounts
	/tmp/nixel-test-accounts

test-accounts-qemu: os.img
	$(PYTHON) tools/tests/test_accounts_qemu.py

test-services-qemu: os.img
	$(PYTHON) tools/tests/test_services_qemu.py

# --- Display / audio -----------------------------------------------------------
test-virgl:
	sh src/kernel/drivers/display/tests/run_virgl_tests.sh

test-audio:
	sh src/system/services/audio/tests/run_mixer_tests.sh
	sh src/apps/doom/tests/run_audio_tests.sh

# --- USB -------------------------------------------------------------------------
test-usb:
	sh src/kernel/drivers/usb/tests/run_tests.sh

test-usb-native:
	sh src/kernel/drivers/usb/tests/run_native_tests.sh

test-usb-handoff:
	sh src/kernel/drivers/usb/tests/run_handoff_tests.sh

test-usb-reset:
	$(PYTHON) tools/tests/test_usb_global_reset.py

test-usb-enumeration:
	$(PYTHON) tools/tests/test_usb_enumeration.py
	$(PYTHON) tools/tests/test_usb_port_changes.py

test-uvc:
	$(CC) -std=c99 -Wall -Wextra -Werror src/kernel/drivers/usb/tests/uvc_test.c src/kernel/drivers/usb/uvc_proto.c -o /tmp/nixel-test-uvc
	/tmp/nixel-test-uvc

# --- Networking / Wi-Fi ------------------------------------------------------------
test-wifi-network:
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror -Wno-pointer-to-int-cast src/kernel/net/tests/wifi_delivery_test.c src/kernel/net/ipv4.c src/kernel/net/udp.c src/kernel/net/dns.c -o /tmp/nixel-wifi-delivery
	/tmp/nixel-wifi-delivery
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror src/kernel/net/tests/dhcp_options_test.c -o /tmp/nixel-dhcp-options
	/tmp/nixel-dhcp-options

test-wifi-crypto:
	CC="$(CC)" $(PYTHON) $(WIFI_SECURITY_DIR)/tests/test_wpa2.py

test-wifi-status:
	$(CC) -std=c99 -O2 -Wall -Wextra -Werror src/system/shell/tests/wifi_status_test.c src/system/shell/wifi_commands.c -o /tmp/nixel-test-wifi-status
	/tmp/nixel-test-wifi-status

# Native b43 firmware parsing and boot, exercised with a register model.
B43_DIR := src/kernel/net/wireless/broadcom/b43
test-b43:
	$(CC) -std=c99 -Wall -Wextra -Werror $(B43_DIR)/tests/firmware_test.c $(B43_DIR)/b43_firmware.c -o /tmp/nixel-test-b43
	/tmp/nixel-test-b43
	$(CC) -std=c99 -Wall -Wextra -Werror $(B43_DIR)/tests/boot_test.c $(B43_DIR)/b43_boot.c $(B43_DIR)/b43_firmware.c -o /tmp/nixel-test-b43-boot
	/tmp/nixel-test-b43-boot

# $(call iwlegacy-test,<name>,<extra flags>,<sources>) builds and runs one test.
IWL_TEST_CFLAGS := -std=c99 -O2 -Wall -Wextra -Werror
IWL_CRYPTO_SO := /tmp/nixel-test-iwlegacy-crypto.so
define iwlegacy-test
	$(CC) $(IWL_TEST_CFLAGS) $(2) $(3) -o /tmp/nixel-test-iwlegacy$(1)
	/tmp/nixel-test-iwlegacy$(1)
endef
test-iwlegacy:
	$(CC) -O2 -fno-builtin -shared -fPIC -DWOLFSSL_USER_SETTINGS -I$(WIFI_SECURITY_DIR) -I$(WIFI_CRYPTO_VENDOR) $(addprefix $(WIFI_SECURITY_DIR)/,wpa2.c ccmp.c handshake.c) $(addprefix $(WIFI_CRYPTO_VENDOR)/wolfcrypt/src/,$(addsuffix .c,sha sha256 hmac hash pwdbased aes)) -o $(IWL_CRYPTO_SO)
	$(call iwlegacy-test,,,$(IWLEGACY_DIR)/tests/3945_test.c $(IWLEGACY_NATIVE))
	$(call iwlegacy-test,-pci,-fno-pie -no-pie,$(IWLEGACY_DIR)/tests/pci_test.c $(IWLEGACY_NATIVE))
	$(call iwlegacy-test,-transport,,$(IWLEGACY_DIR)/tests/transport_test.c $(IWLEGACY_NATIVE))
	$(call iwlegacy-test,-device,-fno-pie -no-pie,$(IWLEGACY_DIR)/tests/device_test.c $(IWLEGACY_DIR)/pci_power.c $(IWLEGACY_NATIVE) $(IWLEGACY_STATION) src/kernel/net/wireless/ieee80211.c $(IWL_CRYPTO_SO))
	$(call iwlegacy-test,-scan,,$(IWLEGACY_DIR)/tests/scan_test.c $(IWLEGACY_NATIVE))
	$(call iwlegacy-test,-power,,$(IWLEGACY_DIR)/tests/power_bridge_test.c $(IWLEGACY_DIR)/power.c src/kernel/net/wireless/ieee80211.c)
	$(call iwlegacy-test,-station,,$(IWLEGACY_DIR)/tests/station_test.c $(IWLEGACY_NATIVE) $(IWLEGACY_STATION) src/kernel/net/wireless/ieee80211.c $(IWL_CRYPTO_SO))
	$(call iwlegacy-test,-bss,,$(IWLEGACY_DIR)/tests/bss_test.c $(IWLEGACY_DIR)/bss.c)
	$(call iwlegacy-test,-protocol,,$(IWLEGACY_DIR)/tests/station_protocol_test.c $(IWLEGACY_NATIVE) $(IWLEGACY_STATION) src/kernel/net/wireless/ieee80211.c $(IWL_CRYPTO_SO))

# --- Apps --------------------------------------------------------------------------
test-irc:
	sh src/apps/irc/tests/run_tests.sh

test-browser-https: browser.bin
	$(PYTHON) src/apps/nixplorer/tests/run_tests.py

MAIL_TEST_SRC := src/apps/mail/mail.c src/apps/mail/render.c $(NIXPLORER_DIR)/engine/dom/document.c \
                 $(NIXPLORER_DIR)/engine/parser/html.c $(NIXPLORER_DIR)/engine/font/font.c
test-mail:
	$(CC) -std=c99 -Wall -Wextra -Werror src/apps/mail/mail.c src/apps/mail/discovery.c src/apps/mail/tests/test_discovery.c -o /tmp/nixel-test-mail-discovery
	/tmp/nixel-test-mail-discovery
	$(CC) -std=c99 -Wall -Wextra -Werror src/apps/mail/mail.c src/apps/mail/tests/test_mail.c -o /tmp/nixel-test-mail
	/tmp/nixel-test-mail
	$(CC) -std=c99 -Wall -Wextra -Werror $(MAIL_TEST_SRC) src/apps/mail/tests/test_render.c -o /tmp/nixel-test-mail-render
	/tmp/nixel-test-mail-render

test-mail-gui:
	$(CC) -std=c99 -Wall -Wextra -Werror $(MAIL_TEST_SRC) src/apps/mail/discovery.c src/apps/nixplorer/engine/net/response.c src/apps/mail/tests/test_gui.c -o /tmp/nixel-test-mail-gui
	/tmp/nixel-test-mail-gui

test-sdk: sdk
	$(PYTHON) tools/tests/test_sdk.py

test-packages:
	$(PYTHON) tools/tests/test_nixpkg.py
