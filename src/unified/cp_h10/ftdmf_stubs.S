    .syntax unified
    .cpu cortex-a9
    .thumb

/* =========================================================================
 * Sony ILCE-1 (gen-1) official 4.00 — Full-Time DMF Thumb-2 Hook Stubs
 * Co-resident on CP Page 2 (0x00113000..0x00113FFF) alongside H10.
 * Strict 8-byte AAPCS stack alignment; zero VFP/NEON/DIV/CNTFRQ.
 * ========================================================================= */

/* FD1 @ 0x008A677C (bl 0x0095AB62 inside 0x008A6590 = A1M2 0x00A1CDD4 twin) */
    .section .stub_ftdmf_h1, "ax", %progbits
    .align 2
    .thumb_func
    .global stub_fd1_m19c
stub_fd1_m19c:
    push    {r1, r2, r3, r4, r12, lr}
    movw    r12, #0xAB63            /* 0x0095AB62 | 1 (Thumb) */
    movt    r12, #0x0095
    blx     r12
    bl      ftdmf_h1_filter_m19c
    pop     {r1, r2, r3, r4, r12, pc}

/* FD2 @ 0x00353220 (bl 0x008A9714 inside 0x003530F4, exact 59.94 Hz) */
    .section .stub_ftdmf_h2, "ax", %progbits
    .align 2
    .thumb_func
    .global stub_fd2_hud
stub_fd2_hud:
    push    {r1, r2, r3, r4, r12, lr}
    movw    r12, #0x9715            /* 0x008A9714 | 1 (Thumb) */
    movt    r12, #0x008A
    blx     r12
    mov     r4, r0                  /* preserve original return value */
    bl      ftdmf_h2_hud_timer
    mov     r0, r4
    pop     {r1, r2, r3, r4, r12, pc}

/* FD3 @ 0x008A8AD4 (bl 0x00948164, pre-hook for +0x12e right before +0x12f) */
    .section .stub_ftdmf_h3, "ax", %progbits
    .align 2
    .thumb_func
    .global stub_fd3_12e
stub_fd3_12e:
    push    {r1, r2, r3, r4, r12, lr}
    bl      ftdmf_h3_filter_12e
    movw    r12, #0x8165            /* 0x00948164 | 1 (Thumb) */
    movt    r12, #0x0094
    blx     r12
    pop     {r1, r2, r3, r4, r12, pc}

/* FD4 @ 0x0098F1C4 (bl 0x0098665C, post-hook for E-mount TLV #7 RX) */
    .section .stub_ftdmf_h4, "ax", %progbits
    .align 2
    .thumb_func
    .global stub_fd4_tlv7
stub_fd4_tlv7:
    push    {r0, r1, r2, r3, r12, lr}
    movw    r12, #0x665D            /* 0x0098665C | 1 (Thumb) */
    movt    r12, #0x0098
    blx     r12
    str     r0, [sp, #0]            /* preserve callee r0 */
    bl      ftdmf_h4_tlv7_post
    pop     {r0, r1, r2, r3, r12, pc}

/* FD5 @ 0x00A2A798 (bl 0x009B370E, 59.94 Hz Core 2 heartbeat / safe cleanup) */
    .section .stub_ftdmf_h5, "ax", %progbits
    .align 2
    .thumb_func
    .global stub_fd5_snap
stub_fd5_snap:
    push    {r0, r1, r2, r3, r12, lr}
    movw    r12, #0x370F            /* 0x009B370E | 1 (Thumb) */
    movt    r12, #0x009B
    blx     r12
    str     r0, [sp, #0]            /* preserve callee r0 */
    bl      ftdmf_h5_frame_post
    pop     {r0, r1, r2, r3, r12, pc}

/* FD6 @ 0x008B3358 (bl 0x003530F4 inside 0x008B3346: pre-hook in r6=0,3..7 incl. AF-S focus lock) */
    .section .stub_ftdmf_h6, "ax", %progbits
    .align 2
    .thumb_func
    .global stub_fd6_pre_3530f4
stub_fd6_pre_3530f4:
    push    {r1, r2, r3, r4, r12, lr}
    mov     r4, r0
    bl      ftdmf_h6_pre_3530f4
    mov     r0, r4
    movw    r12, #0x30F5            /* 0x003530F4 | 1 (Thumb) */
    movt    r12, #0x0035
    blx     r12
    pop     {r1, r2, r3, r4, r12, pc}
