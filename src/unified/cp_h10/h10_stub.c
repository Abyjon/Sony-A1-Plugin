/*
 * Thumb-2 naked trampoline for H10 @ CP VA 0x0073F5C8 (ILCE-1 gen-1 official 4.00).
 * Original 4-byte aligned prologue at 0x0073F5C8:
 *   0x0073F5C8: f0 b5   push {r4, r5, r6, r7, lr}
 *   0x0073F5CA: 03 af   add  r7, sp, #12
 * Resume address: 0x0073F5CD (Thumb bit set).
 */

__attribute__((section(".stub_h10_orig"), naked, used))
void original_staple_start(unsigned seq_obj) {
    __asm__ volatile(
        "push {r4, r5, r6, r7, lr}\n"
        "add  r7, sp, #12\n"
        "b.w  stock_staple_start_resume\n"
    );
}
