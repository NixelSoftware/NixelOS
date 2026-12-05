# Samsung Galaxy S5 (SM-G900F, "klte"). A standalone payload for now; the
# rules live next to the sources. `make ARCH=arm BOARD=klte klte-flash` flashes it.

ARM_HEADERS = $(ARM_COMMON_HEADERS)
ARM_OBJS = $(ARM_STD_OBJS)

include src/kernel/board/klte/klte.mk

arm-kernel: klte-bootimg
