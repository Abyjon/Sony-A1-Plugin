/* SPDX-License-Identifier: GPL-3.0-or-later
 * CP Page 5 (0x0011A000) Thumb-2 hook stubs for Sony ILCE-1 (Gen-1) Firmware 4.00.
 * All 12 VPH P1 sites are within Thumb-2 BL range (+/-16 MiB), zero veneers needed.
 */
.syntax unified
.cpu cortex-a9
.thumb

/* 1. Pre-Gamma RGB Gain @ 0x00AC33EE (r0=R, r1=G, r2=B, r3=phys_ch, r4=logical_disp) */
.section .entry, "ax", %progbits
.balign 4
.global dcal_hook_gain
.thumb_func
dcal_hook_gain:
    push    {r4, lr}
    sub     sp, sp, #8
    str     r4, [sp, #0]
    bl      dcal_cp_on_rgb_gain
    add     sp, sp, #8
    pop     {r4, pc}

/* 2. 3x3 RGB MTX2 @ 0x004B7EF4 (r0=mtx9, r1=phys_ch, r4=logical_disp) */
.section .text.dcal_hooks, "ax", %progbits
.balign 4
.global dcal_hook_mtx2
.thumb_func
dcal_hook_mtx2:
    push    {r4, lr}
    mov     r2, r4
    bl      dcal_cp_on_mtx2
    pop     {r4, pc}

/* 3. 49x3 Gamma LUT @ 0x004B7F04 (r0=gam49x3, r1=phys_ch, r4=logical_disp) */
.balign 4
.global dcal_hook_gamma
.thumb_func
dcal_hook_gamma:
    push    {r4, lr}
    mov     r2, r4
    bl      dcal_cp_on_gamma
    pop     {r4, pc}

/* 4. Nonlinear enhancer enable @ 0x004B7F2A (r0=en, r1=phys_ch, r4=logical_disp) */
.balign 4
.global dcal_hook_enh_en
.thumb_func
dcal_hook_enh_en:
    push    {r4, lr}
    mov     r2, r4
    bl      dcal_cp_on_enh_en
    pop     {r4, pc}

/* 5. Nonlinear enhancer 8B params @ 0x004B7F32 (r0=p8, r1=phys_ch, r4=logical_disp) */
.balign 4
.global dcal_hook_enh8
.thumb_func
dcal_hook_enh8:
    push    {r4, lr}
    mov     r2, r4
    bl      dcal_cp_on_enh8
    pop     {r4, pc}

/* 6. Dual 4-quadrant YCbCr chroma @ 0x004B833E (r0=c32, r1=phys_ch, r5=logical_disp) */
.balign 4
.global dcal_hook_chroma4q
.thumb_func
dcal_hook_chroma4q:
    push    {r4, lr}
    mov     r2, r5
    bl      dcal_cp_on_chroma4q
    pop     {r4, pc}

/* 7. VPH P1 CABC main enable @ 0x004B7668 (r0=en, r1=phys_ch, r5=logical_disp) */
.balign 4
.global dcal_hook_cabc_en
.thumb_func
dcal_hook_cabc_en:
    push    {r4, lr}
    mov     r2, r5
    bl      dcal_cp_on_cabc_en
    pop     {r4, pc}

/* 8. VPH P1 CABC mode @ 0x004B7672 (r0=mode, r1=phys_ch, r5=logical_disp) */
.balign 4
.global dcal_hook_cabc_mode
.thumb_func
dcal_hook_cabc_mode:
    push    {r4, lr}
    mov     r2, r5
    bl      dcal_cp_on_cabc_mode
    pop     {r4, pc}

/* 9. VPH P1 CABC 4B params @ 0x004B767A (r0=p4, r1=phys_ch, r5=logical_disp) */
.balign 4
.global dcal_hook_cabc_p4
.thumb_func
dcal_hook_cabc_p4:
    push    {r4, lr}
    mov     r2, r5
    bl      dcal_cp_on_cabc_p4
    pop     {r4, pc}

/* 10. VPH P1 CABC sub-block enable @ 0x00AC3402 (r0=en, r1=phys_ch, r4=logical_disp) */
.balign 4
.global dcal_hook_cabc_sub_en
.thumb_func
dcal_hook_cabc_sub_en:
    push    {r4, lr}
    mov     r2, r4
    bl      dcal_cp_on_cabc_sub_en
    pop     {r4, pc}

/* 11. VPH P1 CABC sub-block 6B params @ 0x00AC3426 (r0=p6, r1=phys_ch, r4=logical_disp) */
.balign 4
.global dcal_hook_cabc_sub6
.thumb_func
dcal_hook_cabc_sub6:
    push    {r4, lr}
    mov     r2, r4
    bl      dcal_cp_on_cabc_sub6
    pop     {r4, pc}

/* 12. YCbCr->RGB 3x3 s11 matrix @ 0x004B8DDA (r0=m9, r1=phys_ch, r9=logical_disp) */
.balign 4
.global dcal_hook_ycc2rgb
.thumb_func
dcal_hook_ycc2rgb:
    push    {r4, lr}
    mov     r2, r9
    bl      dcal_cp_on_ycc2rgb
    pop     {r4, pc}

/* 13. ReceiverTaskFunc IPC 0xE7 hook @ 0x0041F006 (replaces: cmp r0, #2; bne 0x41f01c) */
.balign 4
.global dcal_hook_ipc_rx
.thumb_func
dcal_hook_ipc_rx:
    cmp     r0, #0xe7
    beq     1f
    cmp     r0, #2
    bne     2f
    ldr     pc, =0x0041f00b
2:
    ldr     pc, =0x0041f01d
1:
    push    {r0-r5, r12, lr}
    mov     r0, r6
    bl      dcal_cp_on_ipc_msg
    pop     {r0-r5, r12, lr}
    ldr     pc, =0x0041f01d
    .ltorg
