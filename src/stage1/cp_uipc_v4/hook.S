/* SPDX-License-Identifier: GPL-3.0-or-later
 * UIPC v4 runtime CP patching protocol originates from Pilot (https://github.com/Himpq/Pilot, GPL-3.0).
 * Adapted for Sony ILCE-1 (gen-1) official firmware 4.00.
 */
.syntax unified
.cpu cortex-a9
.thumb
.section .hook,"ax",%progbits
.align 2
.global cp_receiver_hook
.type cp_receiver_hook,%function
.thumb_func
cp_receiver_hook:
    /* Hook placed at VA 0x0041f000 (NOR 0x00517000+0x000, single 4 KiB sector!).
     * VA 0x0041effe already executed `ldrb r0, [r6]`, so r0 == msg[0].
     * Check cbz r0 FIRST so cmd==0 preserves exact entry NZCV flags too! */
    cbz     r0, .Lzero_command
    cmp     r0, #0x7e
    beq     .Lpatch
    cmp     r0, #5
    b.w     orig_after_cmp5     /* 0x0041f005: beq #0x41f014 (b.w preserves NZCV!) */
.Lzero_command:
    b.w     orig_zero_cmd       /* 0x0041f00b */
.Lpatch:
    mov     r0, r6
    bl      osal_msg_size
    mov     r1, r0
    mov     r0, r6
    bl      cp_patch_apply
    b.w     orig_free_msg       /* 0x0041f01d */
.size cp_receiver_hook, .-cp_receiver_hook
