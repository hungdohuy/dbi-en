/* Addresses in the memory image of DBI 921. The same numbers are in tools/new_look.py. */
dbi_frame_end = 0xad8e20;
dbi_touch_read = 0xac66b0;
ui_assets = 0x1306000;
ENTRY(_start)
SECTIONS {
    . = 0xc15000;                                   /* where DBI's own font was */
    .text : { *(.start) *(.text .text.*) *(.rodata .rodata.*) }
    ASSERT(. <= 0xca4c00, "too much code")
    . = 0x141e000;                                  /* after everything in the file */
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) }
    ASSERT(. <= 0x181e000, "too much memory")
    /DISCARD/ : { *(.comment) *(.note*) }
    .bad : { *(.data .data.*) }
    ASSERT(SIZEOF(.bad) == 0, "initialised data is not supported")
}
