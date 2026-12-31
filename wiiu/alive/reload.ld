OUTPUT_FORMAT("elf32-bigarm")
OUTPUT_ARCH(arm)
SECTIONS {
    . = 0x01200000;
    .all : { *(.head) *(.text*) *(.rodata*) . = ALIGN(32); payload_start = .; }
    /* pack.py puts alive.c behind it, in both builds */
    PAYLOAD_AT = payload_start - insert_start;
    INSERT_SIZE = PAYLOAD_AT + PAYLOAD_SIZE;
    ASSERT(INSERT_SIZE <= 0x3000, "too big for its place")
    .no : { *(.data*) *(.bss*) *(.got*) }
    ASSERT(SIZEOF(.no) == 0, "no data of its own")
}
