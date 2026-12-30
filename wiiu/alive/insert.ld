OUTPUT_FORMAT("elf32-bigarm")
OUTPUT_ARCH(arm)
SECTIONS {
    . = 0x01200000;
    .all : { *(.head) *(.text*) *(.rodata*) . = ALIGN(4); insert_end = .; }
    INSERT_SIZE = insert_end - insert_start;
    .no : { *(.data*) *(.bss*) *(.got*) }
    ASSERT(SIZEOF(.no) == 0, "no data of its own")
}
