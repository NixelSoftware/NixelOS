.section .rodata
.align 4

.global wifi_fw_helper_start
wifi_fw_helper_start:
.incbin "firmware/sd8686_helper.ucode"
.global wifi_fw_helper_end
wifi_fw_helper_end:

.align 4
.global wifi_fw_main_start
wifi_fw_main_start:
.incbin "firmware/sd8686.ucode"
.global wifi_fw_main_end
wifi_fw_main_end:
