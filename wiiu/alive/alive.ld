/* BASE: see build.sh. Code, then data and stack; the last part is for "again" in insert.S */
OUTPUT_FORMAT("elf32-bigarm")
OUTPUT_ARCH(arm)
ENTRY(_start)
SECTIONS {
    . = BASE;
    .text : { *(.init) *(.text*) *(.rodata*) . = ALIGN(32); text_end = .; }
    . = BASE + 0x2000;
    .data : { *(.data.config) *(.data*) . = ALIGN(32); data_end = .; }
    .bss (NOLOAD) : { *(.bss*) *(COMMON) *(.stack) . = ALIGN(32); bss_end = .; }
    settings = BASE + 0x8000;
    ASSERT(text_end <= BASE + 0x2000, "too much code")
    ASSERT(bss_end <= BASE + 0x5000, "too much data")
}
