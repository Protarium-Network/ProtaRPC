/* The pieces in the boot program (at file 0xEAD0, 0xFFFF630C). The image loader
 * puts the hook and ProMote at 0x01700000, but the program then changes over to
 * the Wii's memory layout. They go the way of the first IOS' image, at the same
 * moments, by the program's own copy routine:
 *  - before the changeover, to the end of the part of MEM0 it uses for that
 *  - after it, to 0x01A00000: behind the image's 0x01800000
 *  - which are 0x01200000 and 0x01000000 to the Wii, at the end */
    .syntax unified
    .arm
#ifdef WII_VC                    /* (the Wii VC's boot program, OSv1: at 0xECE8, 0xFFFF64E4) */
    .set COPY, 0xFFFF0DBC
    .set MOVE, 0xFFFF0D24
    .set CHANGE, 0xFFFF5DB4
#define NEXT r5                 /* what it has put into MEM0 so far ends here */
#else
    .set COPY, 0xFFFF0D9C       /* (to, from, bytes) */
    .set MOVE, 0xFFFF0D04       /* same, and clears what it was copied from */
    .set CHANGE, 0xFFFF5BF0
#define NEXT r6
#endif
    .global _start, boot_a, boot_b, boot_c
_start:
/* In place of its call of CHANGE */
boot_a:
    push {r4, lr}
    ldr r0, =0x082D0000
    cmp NEXT, r0                /* no room: not brought along (boot_c sees that) */
    bhi 1f
    mov r1, #0x01700000
    ldr r2, words
    lsl r2, r2, #2
    bl COPY
1:  pop {r4, lr}
    b CHANGE
/* In place of its call of MOVE for the first IOS' image */
boot_b:
    push {r2, r4, r5, lr}
    bl MOVE
    ldr r2, [sp]
    cmp r2, #0x200000           /* the image is that big: the same */
    bhi 1f
    mov r0, #0x01A00000
    ldr r1, =0x082D0000
    ldr r2, words
    lsl r2, r2, #2
    bl COPY
1:  pop {r2, r4, r5, pc}
/* In place of its "mov r2, #0x01000000" at the end (MMU and caches off by then):
 * if they are there, whole, they are called */
boot_c:
    push {r0, r1, r3, lr}
    mov r0, #0x01200000
    ldr r1, words
    mov r2, #0
1:  ldr r3, [r0], #4
    add r2, r3, r2, ror #31
    subs r1, r1, #1
    bne 1b
    ldr r3, sum
    cmp r2, r3
    bne 2f
    ldr r3, entry
    mov lr, pc
    bx r3
2:  mov r2, #0x01000000
    pop {r0, r1, r3, pc}
    .ltorg
words: .word 0
sum:   .word 0
entry: .word 0x01200000
