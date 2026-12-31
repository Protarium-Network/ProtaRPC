/* SPDX-License-Identifier: GPL-2.0-or-later */
    .arm
    .section .init, "ax", %progbits
    .global _start
_start:
    b main

    .macro syscall name, number
    .global \name
\name:
    .word 0xE6000010 | (\number << 5)
    bx lr
    .endm
    syscall os_queue_create, 0x0A
    syscall os_queue_receive, 0x0E
    syscall os_timer_create, 0x11
    syscall os_timer_destroy, 0x14
    syscall os_open, 0x1C
    syscall os_close, 0x1D
    syscall os_read, 0x1E
    syscall os_write, 0x1F
    syscall os_ioctl, 0x21
    syscall os_ioctlv, 0x22
    syscall os_sync_before_read, 0x3F
#ifdef ALIVE_LOG
    syscall os_sync_after_write, 0x40
#endif

    .section .stack, "aw", %nobits
    .align 5
    .space 0x1000
    .global stack_top
stack_top:
