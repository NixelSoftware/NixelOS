ENTRY(_boot)
SECTIONS
{
    . = 0x80008000;

    .text : {
        *(.text.boot)
        *(.text.startup)
        *(.text.stub)
        *(.text*)
    }

    .rodata : {
        *(.rodata*)
    }

    . = ALIGN(16);
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    }

    /DISCARD/ : {
        *(.comment)
        *(.note.GNU-stack)
    }
}
