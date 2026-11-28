ENTRY(_start)

SECTIONS
{
    . = 0xC00000;

    .app_header :
    {
        KEEP(*(.app_header))
    }

    . = 0xC00020;

    .text :
    {
        *(.text.startup .text.startup.*)
        *(.text .text.*)
    }

    .rodata :
    {
        *(.rodata .rodata.*)
    }

    . = ALIGN(0x1000);
    __text_end = .;

    .data :
    {
        *(.data .data.*)
    }

    . = ALIGN(0x1000);
    __data_end = .;

    .bss (NOLOAD) :
    {
        *(.bss .bss.*)
        *(COMMON)
    }

    . = ALIGN(0x1000);
    __bss_end = .;

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.ARM.attributes)
    }
}
