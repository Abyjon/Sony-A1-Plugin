/* ILCE-1 4.00 only. All absolute code/data addresses are CP VAs.
 * Enter by B.W at 0x006ca5c4 (CC develop), only called from 0x006a6312.
 * r0 points to {local CC context, CA}, r1 to the CC argument block.
 * The caller allocated the context on its stack. Change only its private
 * WB exposure index. J, the stock ring, AWB lock and sequence ID stay intact.
 * No calls, no return into this page, no extra stack below Sony's prologue.
 */
.syntax unified
.thumb
.section .stubs, "ax", %progbits
.balign 4
.global stub_awb_first_kept
.type stub_awb_first_kept, %function
.thumb_func
stub_awb_first_kept:
    push    {r4, r5, r6, r7, lr}       /* displaced first halfword */
    movw    r4, #0x6317
    movt    r4, #0x006a
    cmp     lr, r4
    bne     .Lstock
    add     r4, sp, #0x1d4             /* original SP + 0x1c0 */
    cmp     r0, r4
    bne     .Lstock
    add     r5, sp, #0x30              /* original SP + 0x1c */
    cmp     r1, r5
    bne     .Lstock
    ldr     r4, [r0]
    add     r5, sp, #0x1fc             /* original SP + 0x1e8 */
    cmp     r4, r5
    bne     .Lstock
    ldr     r5, [r4, #0x1d0]
    cmp     r5, #0
    beq     .Lstock
    ldrb    r6, [r4, #0x1a]            /* effective AWB */
    cmp     r6, #0
    bne     .Lstock
    ldrb    r6, [r4, #0x89]            /* also require the original AWB setting */
    cmp     r6, #0
    bne     .Lstock
    ldr     r6, [r4, #0x8c]            /* burst or latched S1 */
    subs    r6, #1
    cmp     r6, #2
    bhi     .Lstock
    ldrb    r6, [r4, #0x1c9]
    cmp     r6, #1
    bne     .Lstock
    ldr     r6, [r4, #0x10]            /* Cap_ShareParam required by first WB */
    cmp     r6, #0
    beq     .Lstock
    ldr     r6, [r4, #8]
    subs    r6, #0x20                  /* candidate J, no dereference yet */
    beq     .Lstock
    movw    r7, #0x3510
    add     r7, r6
    ldr     r2, [r0, #4]
    cmp     r7, r2
    bne     .Lstock
    /* CP VA 0x006ca540..0x006ca56c only schedules CaptureInit for
     * ctx+1b4, or the specific +69=0 / +17=3 scene. Do not require a
     * pending flag from a capture that never scheduled it. In that case
     * require the two native measurements (CP VA 0x0024276e) instead.
     * Never synthesize a pending flag or write to the Sony state. */
    ldr     r3, [r1, #0x18c]
    cmp     r3, #0
    beq     .Lstock
    ldrb    r3, [r3, #0x3e8]
    cmp     r3, #1
    beq     .Lready
    cmp     r3, #0
    bne     .Lstock
    ldrb    r3, [r4, #0x1b4]
    cmp     r3, #0
    bne     .Lprior
    ldrb    r3, [r4, #0x69]
    cmp     r3, #0
    bne     .Lpair
    ldrb    r3, [r4, #0x17]
    cmp     r3, #3
    bne     .Lpair
.Lprior:
    /* CaptureInit is shared. An earlier queued group's first development
     * can retire it before this Job runs. Require a fully populated stock
     * result AND this Job's own measurements. The old gains are a validity
     * check only. Do not copy or repair them here. CP VA 0x006cad10. */
    ldr     r7, [r1, #0x14]
    movw    r3, #0xcdd0
    movt    r3, #0x01af
    cmp     r7, r3
    bne     .Lstock
    ldrh    r3, [r7, #4]
    cmp     r3, #0
    beq     .Lstock
    ldrh    r3, [r7, #6]
    cmp     r3, #0
    beq     .Lstock
    ldrh    r3, [r7, #8]
    cmp     r3, #0
    beq     .Lstock
    ldrh    r3, [r7, #10]
    cmp     r3, #0
    beq     .Lstock
.Lpair:
    ldrh    r3, [r2, #0x654]
    cmp     r3, #0
    beq     .Lstock
    ldrh    r3, [r2, #0x656]
    cmp     r3, #0
    beq     .Lstock
.Lready:
    movw    r7, #0x1300                /* CP VA 0x00111300, 64 x 16 bytes */
    movt    r7, #0x0011
    movs    r5, #3                     /* bounded retry if preempted */
.Lscan:
    ldr     r2, [r7]                   /* cheap miss, no exclusive reservation */
    cmp     r2, r6
    bne     .Lskip
.Lclaim:
    ldrex   r2, [r7]
    cmp     r2, r6
    bne     .Lnext
    dmb     ish
    ldr     r2, [r7, #4]
    ldr     r3, [r4, #0x1d0]
    cmp     r2, r3
    bne     .Lnext
    ldr     r3, [r6, #0x208]
    cmp     r2, r3
    bne     .Lnext
    ldr     r3, [r6, #0x210]
    cmp     r3, #1
    bne     .Lnext
    movw    r3, #0x57ec
    add     r3, r6
    ldr     r2, [r3, #0x18]           /* J + 0x5804, group */
    ldr     ip, [r7, #8]
    cmp     r2, ip
    bne     .Lnext
    ldr     r2, [r3]                   /* J + 0x57ec, tag */
    ldr     r3, [r7, #12]
    cmp     r2, r3
    bne     .Lnext
    movs    r2, #0
    strex   r3, r2, [r7]               /* single use, no lock on CC thread */
    cmp     r3, #0
    beq     .Lwon
    subs    r5, #1
    bne     .Lclaim
    b       .Lstock
.Lwon:
    dmb     ish
    str     r2, [r4, #0x1d0]
    movw    r7, #0xc0bc                /* ctrl + 0xbc, last matched group */
    movt    r7, #0x0010
    str     ip, [r7]
    b       .Lstock
.Lnext:
    clrex
.Lskip:
    adds    r7, #16
    uxth    r2, r7
    cmp.w   r2, #0x1700                /* CP VA 0x00111700, exclusive */
    bne     .Lscan
.Lstock:
    add     r7, sp, #12                /* displaced second halfword */
    b.w     cc_awb_resume              /* CP VA 0x006ca5c8 */
.size stub_awb_first_kept, .-stub_awb_first_kept
