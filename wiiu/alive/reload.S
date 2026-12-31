/* SPDX-License-Identifier: GPL-2.0-or-later
 * The ways into reload.c, which explains them. From entry.S of ProMote, by yossariano. */
    .syntax unified
    .arm
    .section .head, "ax", %progbits
    .global insert_start, before
insert_start:
state:                      /* struct state of reload.c */
    .ascii "PRPH"
    .space 92
save:                       /* a cache line of its own */
    .space 32

/* Kernel: r0 the pool's memory, r1 its size. Also for another, smaller one: that goes through */
pool_entry:
    push {r0-r6, lr}
    adr r2, state
    ldr r3, =0x138F0000
    cmp r0, r3
    bne 2f
    ldr r6, [r2, #4]        /* home */
    mov r3, r6
    ldr r4, =INSERT_SIZE
    add r4, r3, r4
1:  ldr r0, [r2], #4
    str r0, [r3], #4
    cmp r3, r4
    blo 1b
    mov r3, r6
1:  mcr p15, 0, r3, c7, c10, 1
    add r3, r3, #32
    cmp r3, r4
    blo 1b
    mov r0, #0
    mcr p15, 0, r0, c7, c10, 4
    mcr p15, 0, r0, c7, c5, 0
    ldr r3, =(0x138F0000 + 0x5000)
    sub r1, r6, r3          /* the pool ends where our place begins */
    str r1, [sp, #4]
2:  adr r2, state
    ldr ip, [r2, #8]
    pop {r0-r6, lr}
    bx ip

/* Kernel: in place of "MMU off", which is done first. The data cache was just cleaned, so what is
 * written now has to be written out at once */
reload_entry:
    adr r2, save
    str lr, [r2]
    mcr p15, 0, r2, c7, c14, 1
    mov r3, #0
    mcr p15, 0, r3, c7, c10, 4
    adr r2, state
    ldr ip, [r2, #12]
    mov lr, pc
    bx ip
    cmp r5, r6              /* the image is in r6 and its IOS in r5; in IOS 9 to 22 the other way */
    movlo r0, r6
    movlo r1, r5
    movhs r0, r5
    movhs r1, r6
    bl give
    adr r2, save
    ldr lr, [r2]
    bx lr

/* Kernel: in place of a read, r0 the file, r1 where to, r2 how much */
read_entry:
    push {r4, lr}
    adr r3, state
    ldr ip, =PAYLOAD_AT
    add ip, r3, ip
    push {r3, ip}
    str ip, [sp]            /* the fifth argument */
    bl read_hook
    add sp, sp, #8
    pop {r4, lr}
    bx lr

/* Boot program: before its jump into the first IOS */
    .global boot_entry
boot_entry:
    push {r0, r1, r3, ip, lr}
    ldr r3, before
    cmp r3, #0
    beq 1f
    mov lr, pc
    bx r3
1:  mov r0, #0x01000000
    mov r1, #0
    bl give
    mov r2, #0x01000000
    pop {r0, r1, r3, ip, pc}
before:
    .word 0

give:
    push {r4, lr}
    adr r2, state
    adr r3, entries
    ldr ip, =INSERT_SIZE
    push {r3, ip}
    str ip, [sp]            /* the fifth argument */
    bl give_hook
    add sp, sp, #8
    pop {r4, pc}
    .balign 4
entries:                    /* struct entries of reload.c */
    .word pool_entry - insert_start, reload_entry - insert_start, read_entry - insert_start, PAYLOAD_AT
    /* Where a kernel has the words: IOS 28..36 and 38; 37 and 41..55; 56..80 and the cIOSes */
    .word 0xffff0d60, 0xffff4441, 0xffff12e4, 0xffff2368, 0xffff178c, 0xffff3385, 0xffff4f71, 0xffff4efd
    .word 0xffff0d64, 0xffff4491, 0xffff12e8, 0xffff23c4, 0xffff179c, 0xffff33d1, 0xffff4fc1, 0xffff4f4d
    .word 0xffff0d80, 0xffff4661, 0xffff131c, 0xffff2584, 0xffff17e8, 0xffff35a1, 0xffff5199, 0xffff5125
    .ltorg
