/* SPDX-License-Identifier: GPL-2.0-or-later
 * Called by the boot program just before it jumps into the game's IOS. MMU and caches are off. */
    .syntax unified
    .arm
    .section .head, "ax", %progbits
    .global insert_start, again, again_end, before
insert_start:
    push {r0, r1, r3, ip, lr}
    /* The code of another plugin that was there first (ProMote), else 0 */
    ldr r3, before
    cmp r3, #0
    beq 1f
    mov lr, pc
    bx r3
1:  mov r0, #0x01000000
    adr r1, insert_start
    ldr ip, =INSERT_SIZE
    add r1, r1, ip
    adr r2, again
    adr r3, again_end
    bl add_alive
    mov r2, #0x01000000
    pop {r0, r1, r3, ip, pc}
    .ltorg
before:
    .word 0

/* A game that asks for another IOS gets this one again: the kernel puts back its first contents and
 * starts over. First what was there before us, which ends with a jump to r0; then our pieces:
 * where to, how many words, and those words; then a 0 */
again:
    adr r0, 1f
    ldr pc, again_end
1:  adr r1, again_end + 4
2:  ldr r2, [r1], #4
    cmp r2, #0
    ldreq r0, =0xFFFF0000
    moveq pc, r0
    ldr r3, [r1], #4
3:  ldr ip, [r1], #4
    str ip, [r2], #4
    subs r3, r3, #1
    bne 3b
    b 2b
    .ltorg
again_end:
