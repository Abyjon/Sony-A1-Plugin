.syntax unified
.cpu cortex-a9
.thumb

.extern precap_on_stage
.extern precap_on_lde
.extern precap_drain_task

/*
 * Fixed-offset Thumb-2 entry stubs in BOOT_GAP (CP VA 0x0010A000):
 *   0x0010A000 : stub_stage_admit  (Hook 1 @ 0x003EFB52, bl #0x00A012F4)
 *   0x0010A040 : stub_lde          (Hook 2 @ 0x003EC832, bl #0x00A0FB62)
 *   0x0010A080 : stub_drain_task   (Mailbox-46 CPU 0 async drain target)
 */

.section .stubs, "ax", %progbits

/* ------------------------------------------------------------------
 * 0x0010A000: Hook 1 - Stage admission (CP VA 0x003EFB52, C1 0x2E7B52)
 * Entry: r0=next_stage, r1=r4=W, r2=is_front(0), r5=old_stage, lr=0x003EFB57
 * C fn : uint32_t precap_on_stage(next_stage, W, is_front, old_stage)
 *   returns 0xFFFFFFFF -> tail-call orig_stage_admit (bit-exact regs/APSR)
 *   returns 0 or 1     -> return directly to caller with r0=0/1
 * ------------------------------------------------------------------ */
.balign 64
.global stub_stage_admit
.type stub_stage_admit, %function
.thumb_func
stub_stage_admit:
    push    {r0, r1, r2, r3, r12, lr}
    mrs     r3, apsr
    push    {r3, r4}
    mov     r3, r5
    bl      precap_on_stage
    cmn     r0, #1
    beq     .Ltail_orig_stage
    str     r0, [sp, #8]
    pop     {r3, r4}
    msr     apsr_nzcvq, r3
    pop     {r0, r1, r2, r3, r12, pc}
.Ltail_orig_stage:
    pop     {r3, r4}
    msr     apsr_nzcvq, r3
    pop     {r0, r1, r2, r3, r12, lr}
    b.w     orig_stage_admit
.size stub_stage_admit, .-stub_stage_admit

/* ------------------------------------------------------------------
 * 0x0010A040: Hook 2 - LastDetectionEnd (CP VA 0x003EC832, C1 0x2E4832)
 * Entry: r0=gid, r1=send_1016, r2=auto_clear_bb, lr=0x003EC837
 * Tail : b.w orig_lde (0x00A0FB62)
 * ------------------------------------------------------------------ */
.balign 64
.global stub_lde
.type stub_lde, %function
.thumb_func
stub_lde:
    push    {r0, r1, r2, r3, r12, lr}
    mrs     r3, apsr
    push    {r3, r4}
    bl      precap_on_lde
    pop     {r3, r4}
    msr     apsr_nzcvq, r3
    pop     {r0, r1, r2, r3, r12, lr}
    b.w     orig_lde
.size stub_lde, .-stub_lde

/* ------------------------------------------------------------------
 * 0x0010A080: Mailbox-46 (CPU 0) async drain callback
 * Called via 0x00A01FED with r0 = arg0
 * ------------------------------------------------------------------ */
.balign 64
.global stub_drain_task
.type stub_drain_task, %function
.thumb_func
stub_drain_task:
    b.w     precap_drain_task
.size stub_drain_task, .-stub_drain_task
