.syntax unified
.cpu cortex-a9
.thumb
.section .stubs,"ax",%progbits
.balign 64
.global stub_gamma_calc
.type stub_gamma_calc, %function
.thumb_func
stub_gamma_calc:
    push    {r0, r1, r2, r3, r4, r5, r12, lr}  /* 32 B, 8-byte aligned */
    mrs     r4, apsr
    mov     r0, sb                     /* r9 = gamma input struct */
    add     r1, sp, #32                /* exact caller SP */
    ldr     r2, [sp, #4]               /* orig r1 = stock curve ptr */
    bl      fl23_on_gamma_calc         /* updates [sp_caller+0x34] & returns ptr */
    str     r0, [sp, #4]               /* update saved r1 */
    msr     apsr_nzcvq, r4
    pop     {r0, r1, r2, r3, r4, r5, r12, lr}
    ldrb.w  r2, [sb, #0x37]            /* exact original instruction */
    b.w     ret_h2_gamma_calc          /* resume @ 0x003CB900 */
.size stub_gamma_calc, .-stub_gamma_calc

/* ------------------------------------------------------------------
 * 0x00114080: H3 @ CP VA 0x003CC300 (orig add.w r3, r2, r0, lsl #2)
 * Patched with B.W stub_gamma_desc (preserves LR = slot!).
 * r1 = row, lr = slot, r0 = 7*row, r2 = 0x00FCE82C -> sets r3 = &row_ptrs[0].
 * ------------------------------------------------------------------ */
.balign 64
.global stub_gamma_desc
.type stub_gamma_desc, %function
.thumb_func
stub_gamma_desc:
    push    {r0, r1, r2, r3, r4, r5, r12, lr}  /* 32 B, 8-byte aligned */
    mrs     r4, apsr
    add.w   r3, r2, r0, lsl #2         /* stock_row_base = r2 + (r0 << 2) */
    mov     r0, r1                     /* row */
    mov     r1, lr                     /* slot */
    mov     r2, r3                     /* stock_row_base */
    movs    r3, #3                     /* site_id = 3 */
    bl      fl23_on_gamma_rowbase      /* returns row_base */
    str     r0, [sp, #12]              /* overwrite saved r3 */
    msr     apsr_nzcvq, r4
    pop     {r0, r1, r2, r3, r4, r5, r12, lr}
    b.w     ret_h3_gamma_desc          /* resume @ 0x003CC304 */
.size stub_gamma_desc, .-stub_gamma_desc

/* ------------------------------------------------------------------
 * 0x001140C0: H4 @ CP VA 0x003CC1D0 (orig add.w r2, r3, r2, lsl #2)
 * Patched with B.W stub_gamma_meta1 (preserves LR = slot!).
 * r1 = row, lr = slot, r2 = 7*uxtb(row), r3 = 0x00FCE82C -> sets r2 = &row_ptrs[0].
 * ------------------------------------------------------------------ */
.balign 64
.global stub_gamma_meta1
.type stub_gamma_meta1, %function
.thumb_func
stub_gamma_meta1:
    push    {r0, r1, r2, r3, r4, r5, r12, lr}  /* 32 B, 8-byte aligned */
    mrs     r4, apsr
    add.w   r2, r3, r2, lsl #2         /* stock_row_base = r3 + (r2 << 2) */
    uxtb    r0, r1                     /* row & 0xFF */
    mov     r1, lr                     /* slot */
    movs    r3, #4                     /* site_id = 4 */
    bl      fl23_on_gamma_rowbase      /* returns row_base */
    str     r0, [sp, #8]               /* overwrite saved r2 */
    msr     apsr_nzcvq, r4
    pop     {r0, r1, r2, r3, r4, r5, r12, lr}
    b.w     ret_h4_gamma_meta1         /* resume @ 0x003CC1D4 */
.size stub_gamma_meta1, .-stub_gamma_meta1

/* ------------------------------------------------------------------
 * 0x00114100: H5 @ CP VA 0x003CC21C (orig add.w r2, r3, r2, lsl #2)
 * Patched with B.W stub_gamma_meta2 (preserves LR = slot!).
 * r1 = row, lr = slot, r2 = 7*uxtb(row), r3 = 0x00FCE82C -> sets r2 = &row_ptrs[0].
 * ------------------------------------------------------------------ */
.balign 64
.global stub_gamma_meta2
.type stub_gamma_meta2, %function
.thumb_func
stub_gamma_meta2:
    push    {r0, r1, r2, r3, r4, r5, r12, lr}  /* 32 B, 8-byte aligned */
    mrs     r4, apsr
    add.w   r2, r3, r2, lsl #2         /* stock_row_base = r3 + (r2 << 2) */
    uxtb    r0, r1                     /* row & 0xFF */
    mov     r1, lr                     /* slot */
    movs    r3, #5                     /* site_id = 5 */
    bl      fl23_on_gamma_rowbase      /* returns row_base */
    str     r0, [sp, #8]               /* overwrite saved r2 */
    msr     apsr_nzcvq, r4
    pop     {r0, r1, r2, r3, r4, r5, r12, lr}
    b.w     ret_h5_gamma_meta2         /* resume @ 0x003CC220 */
.size stub_gamma_meta2, .-stub_gamma_meta2
