/*
 * Thumb-2 naked hook trampolines for ILCE-1 (gen-1) official 4.00 Track A-v9 (9 hooks, single 4 KiB page):
 *   H1 @ 0x00287406 : stub_moni         (H_MONI Bird/Animal, orig BL 0x00287980)
 *   H2 @ 0x0074AAC4 : stub_guide        (H_GUIDE, orig ldr r0,[r0,#12]; ldr r1,[r0])
 *   H3 @ 0x008D4400 : stub_ring2_latest (get_ring2_bird_animal, orig movt r0,#0x134)
 *   H4 @ 0x008D441C : stub_ring2_by_id  (get_ring2_by_id, orig bl 0x008D46BC)
 *   H5 @ 0x008D4510 : stub_human_latest (get_ring_human_face_eye, orig mla r0,r0,r2,r1)
 *   H6 @ 0x008D4524 : stub_human_by_id  (get_human_by_id, orig bl 0x008D49E2)
 *   H7 @ 0x0028741C : stub_moni_human   (H_MONI Human branch, orig BL 0x00287BA4)
 *   H8 @ 0x00379D78 : stub_af           (RT Tracking local AF target, orig add.w r0,r5,#52)
 *   H9 @ 0x00302BAC : stub_yc           (RT Tracking Yc frame box, orig push {r4,r5,r7,lr}; add r7,sp,#8)
 *
 * Strictly maintains 8-byte AAPCS stack alignment on every call!
 */

__attribute__((section(".stub_moni"), naked, used))
void stub_moni(void) {
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mrs  r3, apsr\n"
        "push {r3, r4}\n"
        "bl   p1s3_on_moni\n"
        "pop  {r3, r4}\n"
        "msr  apsr_nzcvq, r3\n"
        "pop  {r0, r1, r2, r3, r12, lr}\n"
        "b.w  stock_moni_target\n"
    );
}

/*
 * H2 @ CP VA 0x0074AAC4 (live-verified 7.525 & 7.527):
 *   r0 = BedDrv, r2 = count, r9 = built, sp+0x10 = batch[count] (96 B each).
 *   After push {r0-r3,r12,lr} (24 B) + push {r3,r4} (8 B) = 32 B -> batch = sp + 48!
 */
__attribute__((section(".stub_guide"), naked, used))
void stub_guide(void) {
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mrs  r3, apsr\n"
        "push {r3, r4}\n"
        "mov  r1, r2\n"
        "add  r2, sp, #48\n"
        "mov  r3, r9\n"
        "bl   p1s3_on_guide\n"
        "pop  {r3, r4}\n"
        "msr  apsr_nzcvq, r3\n"
        "pop  {r0, r1, r2, r3, r12, lr}\n"
        "ldr  r0, [r0, #12]\n"
        "ldr  r1, [r0]\n"
        "b.w  stock_guide_resume\n"
    );
}

__attribute__((section(".stub_ring2_latest"), naked, used))
void stub_ring2_latest(void) {
    __asm__ volatile(
        "push {r1, r2, r3, r4, r12, lr}\n"
        "bl   p1s3_get_ring2_latest\n"
        "pop  {r1, r2, r3, r4, r12, pc}\n"
    );
}

__attribute__((section(".stub_ring2_by_id"), naked, used))
void stub_ring2_by_id(void) {
    __asm__ volatile(
        "push {r4, lr}\n"
        "bl   stock_ring2_by_id\n"
        "bl   p1s3_filter_ring2\n"
        "pop  {r4, pc}\n"
    );
}

__attribute__((section(".stub_human_latest"), naked, used))
void stub_human_latest(void) {
    __asm__ volatile(
        "push {r1, r2, r3, r4, r12, lr}\n"
        "bl   p1s3_get_human_latest\n"
        "pop  {r1, r2, r3, r4, r12, pc}\n"
    );
}

__attribute__((section(".stub_human_by_id"), naked, used))
void stub_human_by_id(void) {
    __asm__ volatile(
        "push {r4, lr}\n"
        "bl   stock_human_by_id\n"
        "bl   p1s3_filter_human\n"
        "pop  {r4, pc}\n"
    );
}

__attribute__((section(".stub_moni_human"), naked, used))
void stub_moni_human(void) {
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mrs  r3, apsr\n"
        "push {r3, r4}\n"
        "bl   p1s3_on_moni\n"
        "pop  {r3, r4}\n"
        "msr  apsr_nzcvq, r3\n"
        "pop  {r0, r1, r2, r3, r12, lr}\n"
        "b.w  stock_moni_human_target\n"
    );
}

/*
 * H8 @ CP VA 0x00379D78 (4-byte aligned, Codex 7.603 verified):
 *   SP on entry belongs to stock AF frame; local ObjectData copy sits at entry sp+384 -> +32 = sp+416.
 *   r10 = AF context struct I (I[0]==0 primary AF, I[119]==1, I[44]==2).
 */
__attribute__((section(".stub_af"), naked, used))
void stub_af(void) {
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mrs  r3, apsr\n"
        "push {r3, r4}\n"
        "add  r0, sp, #416\n"
        "mov  r1, r10\n"
        "bl   p1s3_on_rt_af\n"
        "pop  {r3, r4}\n"
        "msr  apsr_nzcvq, r3\n"
        "pop  {r0, r1, r2, r3, r12, lr}\n"
        "add.w r0, r5, #52\n"
        "b.w  stock_af_resume\n"
    );
}

/*
 * H9 @ CP VA 0x00302BAC (4-byte aligned, Codex 7.603 verified):
 *   Trampoline into stock Yc tracking-box formatter after optional stack-local X copy override in stub_yc().
 */
__attribute__((section(".stub_yc_original"), naked, used))
void original_yc(unsigned *receiver) {
    __asm__ volatile(
        "push {r4, r5, r7, lr}\n"
        "add  r7, sp, #8\n"
        "b.w  stock_yc_resume\n"
    );
}
