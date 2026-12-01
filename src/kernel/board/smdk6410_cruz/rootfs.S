.section .data
.align 4

.global cruz_root_start
cruz_root_start:
.incbin "build/arm-iphone3g-full/root.img"
.global cruz_root_end
cruz_root_end:
