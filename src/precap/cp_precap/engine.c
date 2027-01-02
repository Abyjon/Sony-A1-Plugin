#include "precap_abi.h"

/*
 * ILCE-1 (gen-1) 4.00 Phase B v1.1: Pure-RAM CP 30 fps Rolling Pre-Capture Engine
 *
 * Strict invariants:
 *   - Integer-only Cortex-A9 Thumb-2 (0 VFP/NEON, 0 CNTFRQ, -mno-unaligned-access).
 *   - Native CNTPCT (mrrc p15,#0,...,c14), MPIDR, ldrex/strex SMP atomics & spinlock,
 *     dmb ish + DCCMVAC + dsb sy for AP DMA / cross-core coherency.
 *   - Spinlock is NEVER held across any Sony firmware call (zero deadlock guarantee).
 *   - All ring mutations & Sony Gate 7 / eviction calls execute STRICTLY on CPU 0
 *     Mailbox 46 single-threaded paths (old_stage==6 && next_stage==7 or
 *     precap_drain_task) guarded by atomic c->draining mutex. Non-6->7 calls
 *     (including CPU 3) return PRECAP_TAIL_ORIG without touching the ring.
 *   - Verified ILCE-1 4.00 eviction chain:
 *       0x00A0032A (ticket_check) -> 0x00A0037C (ticket_pop) ->
 *       0x00A08388 (mask_retire)  -> 0x0040BE94 (mask_sweep) ->
 *       0x003EAA80 on aux/meta slots (0x12/9/0xa/0x10/0x11/0xe/0x13; NEVER slot 0) ->
 *       0x00A062B4(J) (reads J+0x5AC8 first, releases slot 0 RAW, refunds 0x003EDE44 credit) ->
 *       0x00A014F2(W) (wrapper & parent J release).
 */

typedef uint32_t (*fn_stage_admit_t)(uint32_t stage, uint32_t w_ptr, uint32_t is_front);
typedef void     (*fn_stage_prepare_t)(uint32_t stage, uint32_t w_ptr);
typedef void     (*fn_stage_post_t)(uint32_t w_ptr);
typedef uint32_t (*fn_ticket_t)(uint32_t kind, uint32_t unused, uint32_t gid, uint32_t exp_idx, uint32_t mode);
typedef uint32_t (*fn_w_u32_t)(uint32_t w_ptr);
typedef void     (*fn_release_slot_t)(uint32_t j_ptr, uint32_t slot_idx, uint32_t a2, uint32_t a3);
typedef void     (*fn_j_void_t)(uint32_t j_ptr);
typedef uint32_t (*fn_mbox_post_t)(uint32_t mbox_obj, const uint32_t *desc20, uint32_t a0, uint32_t a1);

static inline uint32_t get_cpu_id(void) {
    uint32_t mpidr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
    return mpidr & 3u;
}

static inline void read_cntpct(uint32_t *lo, uint32_t *hi) {
    uint32_t a, b;
    __asm__ volatile(
        "isb\n\t"
        "mrrc p15, #0, %0, %1, c14"
        : "=r"(a), "=r"(b)
        :
        : "memory");
    *lo = a;
    *hi = b;
}

static inline uint32_t atomic_inc_return(volatile uint32_t *addr) {
    uint32_t val, status;
    __asm__ volatile(
        "1:\n\t"
        "ldrex %0, [%2]\n\t"
        "add   %0, %0, #1\n\t"
        "strex %1, %0, [%2]\n\t"
        "cmp   %1, #0\n\t"
        "bne   1b\n\t"
        "dmb   ish\n\t"
        : "=&r"(val), "=&r"(status)
        : "r"(addr)
        : "cc", "memory");
    return val;
}

static inline void atomic_or(volatile uint32_t *addr, uint32_t mask) {
    uint32_t val, status;
    __asm__ volatile(
        "1:\n\t"
        "ldrex %0, [%2]\n\t"
        "orr   %0, %0, %3\n\t"
        "strex %1, %0, [%2]\n\t"
        "cmp   %1, #0\n\t"
        "bne   1b\n\t"
        "dmb   ish\n\t"
        : "=&r"(val), "=&r"(status)
        : "r"(addr), "r"(mask)
        : "cc", "memory");
}

static void flush_range(uint32_t va, uint32_t bytes);

/* Bounded SMP lock: never wedge CP forever if the owner dies mid-critical-section.
 * After ~16.7M retries (~100-300 ms) force-reclaim once and latch FAULT_FROZEN so
 * the stage hook degrades to stock passthrough instead of hanging the camera. */
__attribute__((noinline))
static void spin_lock(volatile uint32_t *lock) {
    uint32_t tmp, status, left = 0x01000000u;
    __asm__ volatile(
        "1:\n\t"
        "ldrex %0, [%3]\n\t"
        "cmp   %0, #0\n\t"
        "bne   2f\n\t"
        "mov   %0, #1\n\t"
        "strex %1, %0, [%3]\n\t"
        "cmp   %1, #0\n\t"
        "beq   3f\n\t"
        "2:\n\t"
        "subs  %2, %2, #1\n\t"
        "bne   1b\n\t"
        "mov   %1, #1\n\t"
        "mov   %0, #1\n\t"
        "str   %0, [%3]\n\t"
        "dmb   ish\n\t"
        "b     4f\n\t"
        "3:\n\t"
        "mov   %1, #0\n\t"
        "dmb   ish\n\t"
        "4:\n\t"
        : "=&r"(tmp), "=&r"(status), "+r"(left)
        : "r"(lock)
        : "cc", "memory");
    if (status) {
        lock[1] = CP_ST_FAULT_FROZEN; /* active_state */
        lock[27] = CP_ERR_LOCK_TIMEOUT; /* last_err_code */
        flush_range(PRECAP_CTRL_VA, 256u);
    }
}

static inline void spin_unlock(volatile uint32_t *lock) {
    __asm__ volatile("dmb ish" ::: "memory");
    *lock = 0u;
}

static inline void clean_line32(uint32_t va) {
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(va) : "memory");
}

__attribute__((noinline))
static void flush_range(uint32_t va, uint32_t bytes) {
    __asm__ volatile("dsb sy" ::: "memory");
    uint32_t cur = va & ~31u;
    uint32_t end = va + bytes;
    while (cur < end) {
        clean_line32(cur);
        cur += 32u;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static inline int ptr_ok(uint32_t p, uint32_t max_off) {
    if (p < 0x00100000u || p >= 0x80000000u || (p & 3u) != 0u)
        return 0;
    uint32_t end = p + max_off + 4u;
    if (end < p || end > 0x80000000u)
        return 0;
    /* Exclude live-verified unmapped guard page 0x010C0000..0x010C0FFF */
    if (p < 0x010C1000u && end > 0x010C0000u)
        return 0;
    return 1;
}

static inline uint32_t rd_u32(uint32_t va) {
    return *(const volatile uint32_t *)va;
}

static inline uint16_t rd_u16(uint32_t va) {
    return *(const volatile uint16_t *)va;
}

static inline volatile PrecapCtrl *ctrl_ptr(void) {
    return (volatile PrecapCtrl *)PRECAP_CTRL_VA;
}

static inline volatile PrecapSlot *slot_ptr(uint32_t idx) {
    return (volatile PrecapSlot *)(PRECAP_RING_VA + idx * 64u);
}

__attribute__((noinline))
static void emit_diag(
    volatile PrecapCtrl *c,
    uint8_t kind,
    uint32_t gid,
    uint32_t exp_idx,
    uint32_t tag,
    uint32_t w_ptr,
    uint32_t j_ptr,
    uint32_t raw_h,
    uint32_t meta_h,
    uint32_t adtime,
    uint32_t ring_count,
    uint32_t d0,
    uint32_t d1
) {
    if ((c->cmd_flags & CP_FLAG_DIAG_ENABLE) == 0u)
        return;
    uint32_t ts_lo = 0u, ts_hi = 0u;
    read_cntpct(&ts_lo, &ts_hi);
    uint32_t seq = atomic_inc_return(&c->diag_write_seq);
    uint32_t idx = (seq - 1u) & PRECAP_DIAG_MASK;
    uint32_t rec_va = PRECAP_DIAG_VA + idx * 64u;
    volatile PrecapDiagRec *r = (volatile PrecapDiagRec *)rec_va;

    r->seq        = seq;
    r->kind       = kind;
    r->cpu_id     = (uint8_t)get_cpu_id();
    r->state      = (uint8_t)(c->active_state & 0xFFu);
    r->cmd        = (uint8_t)(c->cmd_mode & 0xFFu);
    r->ts_lo      = ts_lo;
    r->ts_hi      = ts_hi;
    r->epoch      = c->active_epoch;
    r->gid        = gid;
    r->exp_idx    = exp_idx;
    r->tag        = tag;
    r->w_ptr      = w_ptr;
    r->j_ptr      = j_ptr;
    r->raw_h      = raw_h;
    r->meta_h     = meta_h;
    r->adtime     = adtime;
    r->ring_count = ring_count;
    r->detail0    = d0;
    r->detail1    = d1;

    c->last_ts_lo = ts_lo;
    c->last_ts_hi = ts_hi;
    flush_range(rec_va, 64u);
}

/* Copy 64-byte ring slot by words (strictly aligned). */
static void copy_slot_out(PrecapSlot *dst, const volatile PrecapSlot *src) {
    uint32_t *d = (uint32_t *)dst;
    const volatile uint32_t *s = (const volatile uint32_t *)src;
    for (uint32_t i = 0; i < 16u; ++i) d[i] = s[i];
}

static void zero_slot(volatile PrecapSlot *dst) {
    volatile uint32_t *d = (volatile uint32_t *)dst;
    for (uint32_t i = 0; i < 16u; ++i) d[i] = 0u;
}

static void record_fault(volatile PrecapCtrl *c, uint32_t err, uint32_t detail, const PrecapSlot *s) {
    c->evict_err_cnt += 1u;
    c->last_err_code = err;
    c->last_err_detail = detail;
    c->active_state = CP_ST_FAULT_FROZEN;
    emit_diag(c, DIAG_FAULT,
              s ? s->gid : c->active_gid,
              s ? s->exp_idx : 0u,
              s ? s->tag : 0u,
              s ? s->w_ptr : 0u,
              s ? s->j_ptr : 0u,
              s ? s->raw_h : 0u,
              s ? s->meta_h : 0u,
              s ? s->adtime : 0u,
              c->ring_count, err, detail);
    flush_range(PRECAP_CTRL_VA, 256u);
}

/* Pop FIFO head slot under lock. Returns 1 if a slot was popped, 0 if ring empty. */
static int ring_pop_head(volatile PrecapCtrl *c, PrecapSlot *out) {
    spin_lock(&c->lock_word);
    if (c->ring_count == 0u) {
        spin_unlock(&c->lock_word);
        return 0;
    }
    uint32_t old_head = c->ring_head;
    volatile PrecapSlot *sp = slot_ptr(old_head);
    copy_slot_out(out, sp);
    zero_slot(sp);
    uint32_t next_head = old_head + 1u;
    if (next_head >= PRECAP_RING_CAP) next_head = 0u;
    c->ring_head = next_head;
    c->ring_count -= 1u;
    spin_unlock(&c->lock_word);
    flush_range(PRECAP_RING_VA + old_head * 64u, 64u);
    return 1;
}

/* Execute verified ILCE-1 4.00 exclusive CP eviction chain on one popped frame.
 * Caller MUST NOT hold c->lock_word!
 * Returns 0 on success, non-zero CP_ERR_* on failure (leaves FAULT_FROZEN set).
 */
static uint32_t evict_one_frame(volatile PrecapCtrl *c, const PrecapSlot *s, uint8_t diag_kind) {
    fn_ticket_t       fn_tchk  = (fn_ticket_t)(CP_FN_TICKET_CHECK_VA | 1u);
    fn_ticket_t       fn_tpop  = (fn_ticket_t)(CP_FN_TICKET_POP_VA | 1u);
    fn_w_u32_t        fn_mret  = (fn_w_u32_t)(CP_FN_MASK_RETIRE_VA | 1u);
    fn_w_u32_t        fn_mswp  = (fn_w_u32_t)(CP_FN_MASK_SWEEP_VA | 1u);
    fn_release_slot_t fn_rslot = (fn_release_slot_t)(CP_FN_RELEASE_SLOT_VA | 1u);
    fn_j_void_t       fn_rraw  = (fn_j_void_t)(CP_FN_RAW_RELEASE_VA | 1u);
    fn_w_u32_t        fn_wfree = (fn_w_u32_t)(CP_FN_WRAPPER_FREE_VA | 1u);

    if (!ptr_ok(s->w_ptr, 0x28u) || !ptr_ok(s->j_ptr, 0x62F0u)) {
        record_fault(c, CP_ERR_BAD_PTR, s->w_ptr, s);
        return CP_ERR_BAD_PTR;
    }
    /* Re-check the live frame still matches the 6->7 snapshot before touching any
     * stock ticket/mask/RAW/J/W handle. Prevents double- or stale-release if the
     * stock pipeline recycled/mutated this frame while it sat in the CP ring. */
    if (rd_u32(s->w_ptr) != s->j_ptr ||
        rd_u32(s->j_ptr + 0x56F0u) != s->raw_h ||
        rd_u32(s->j_ptr + 0x5738u) != s->meta_h) {
        record_fault(c, CP_ERR_STALE_SLOT, s->exp_idx, s);
        return CP_ERR_STALE_SLOT;
    }

    /* 1. Verify & pop exact (gid, exp_idx) ticket from Q0:
     *    - Fast path (no previous burst in Stage 7): head matches -> stock mode=0 pop.
     *      (Pass quiet=1 to fn_tchk 0x00A0032A -> 0x00A00C8C so overlap emits 0 CP warning logs.)
     *    - Overlap path (previous committed burst still draining Stage 7 ahead in Q0):
     *      stock mode=2 (0x00A0037C -> 0x00A00E66 -> 0x00A00E1E) atomically unlinks ONLY this
     *      exact (gid, exp_idx) node from anywhere in Q0 under Mutex #9 without touching the
     *      previous committed burst's head tickets! (Same call as stock CP VA 0x009FE48E.)
     */
    if (fn_tchk(1u, 0u, s->gid, s->exp_idx, 1u) == 1u) {
        if (fn_tpop(1u, 0u, s->gid, s->exp_idx, 0u) != 1u) {
            record_fault(c, CP_ERR_TICKET_POP, s->exp_idx, s);
            return CP_ERR_TICKET_POP;
        }
    } else {
        if (fn_tpop(1u, 0u, s->gid, s->exp_idx, 2u) != 1u) {
            record_fault(c, CP_ERR_TICKET_CHECK, s->exp_idx, s);
            return CP_ERR_TICKET_CHECK;
        }
    }

    /* 2. Retire external feedback mask (0x2C0 -> 0x280 -> 0x000) */
    uint32_t rc_m = fn_mret(s->w_ptr);
    if (rc_m != 0u) {
        record_fault(c, CP_ERR_MASK_RETIRE, rc_m, s);
        return CP_ERR_MASK_RETIRE;
    }
    uint32_t rc_s = fn_mswp(s->w_ptr);
    if (rc_s != 0u) {
        record_fault(c, CP_ERR_MASK_SWEEP, rc_s, s);
        return CP_ERR_MASK_SWEEP;
    }

    /* 3. Release metadata & auxiliary slots covered by stock 0x00A05B90..0x00A05C28.
     *    STRICTLY NEVER call 0x003EAA80 on slot 0 here: 0x00A062B4 MUST read original
     *    *(J+0x5AC8) first before internally calling 0x003EAA80(J, 0, 2, 0) and
     *    passing that value to 0x003EDE44(2, r4)!
     */
    if (rd_u32(s->j_ptr + 0x5738u) != 0xFFFFFFFFu) {
        fn_rslot(s->j_ptr, 0x12u, 2u, 0u);
    }
    if (rd_u32(s->j_ptr + 0x5714u) != 0xFFFFFFFFu) {
        fn_rslot(s->j_ptr, 0x09u, 0u, 0u);
    }
    if (rd_u32(s->j_ptr + 0x5718u) != 0xFFFFFFFFu) {
        fn_rslot(s->j_ptr, 0x0Au, 0u, 0u);
    }
    if (rd_u32(s->j_ptr + 0x5730u) != 0xFFFFFFFFu) {
        fn_rslot(s->j_ptr, 0x10u, 0u, 0u);
    }
    if (rd_u32(s->j_ptr + 0x5734u) != 0xFFFFFFFFu) {
        fn_rslot(s->j_ptr, 0x11u, 0u, 0u);
    }
    if (rd_u32(s->j_ptr + 0x5728u) != 0xFFFFFFFFu) {
        fn_rslot(s->j_ptr, 0x0Eu, 0u, 0u);
    }
    if (rd_u32(s->j_ptr + 0x56F4u) != 0u &&
        rd_u32(s->j_ptr + 0x573Cu) != 0xFFFFFFFFu) {
        fn_rslot(s->j_ptr, 0x13u, 2u, 0u);
    }

    /* 4. Release exclusive RAW handle (J+0x56F0, slot 0) + refund CP credit via 0x003EDE44 */
    fn_rraw(s->j_ptr);

    /* 5. Release parent frame J (decrements G+4) and return wrapper W to pool */
    (void)fn_wfree(s->w_ptr);

    spin_lock(&c->lock_word);
    c->evicted_round += 1u;
    c->evicted_total += 1u;
    if (diag_kind == DIAG_CANCEL_ONE || diag_kind == DIAG_CANCEL_TRAIL) {
        c->cancelled_round += 1u;
    }
    uint32_t rem = c->ring_count;
    spin_unlock(&c->lock_word);

    emit_diag(c, diag_kind, s->gid, s->exp_idx, s->tag,
              s->w_ptr, s->j_ptr, s->raw_h, s->meta_h, s->adtime,
              rem, c->evicted_round, c->evicted_total);
    flush_range(PRECAP_CTRL_VA, 256u);
    return CP_ERR_NONE;
}

/* Atomic drain-guard helpers so ring drain cannot run concurrently or re-entrantly */
static int try_enter_drain(volatile PrecapCtrl *c) {
    spin_lock(&c->lock_word);
    if (c->draining != 0u) {
        spin_unlock(&c->lock_word);
        return 0;
    }
    c->draining = 1u;
    spin_unlock(&c->lock_word);
    return 1;
}

static void leave_drain(volatile PrecapCtrl *c) {
    spin_lock(&c->lock_word);
    c->draining = 0u;
    spin_unlock(&c->lock_word);
}

/* Commit all retained frames currently in the FIFO ring to Sony Gate 7.
 * Caller runs STRICTLY on CPU 0 Mailbox 46 and MUST NOT hold c->lock_word.
 */
static void flush_ring_commit(volatile PrecapCtrl *c) {
    if (!try_enter_drain(c))
        return;

    fn_stage_admit_t   fn_admit = (fn_stage_admit_t)(CP_FN_STAGE_ADMIT_VA | 1u);
    fn_stage_prepare_t fn_prep  = (fn_stage_prepare_t)(CP_FN_STAGE_PREPARE_VA | 1u);
    fn_stage_post_t    fn_post  = (fn_stage_post_t)(CP_FN_STAGE_POST_VA | 1u);

    spin_lock(&c->lock_word);
    if (c->active_state != CP_ST_FAULT_FROZEN) {
        c->active_state = CP_ST_COMMITTING;
    }
    spin_unlock(&c->lock_word);

    PrecapSlot s;
    uint32_t flushed = 0u;
    while (ring_pop_head(c, &s)) {
        if (!ptr_ok(s.w_ptr, 0x28u)) {
            record_fault(c, CP_ERR_BAD_PTR, s.w_ptr, &s);
            leave_drain(c);
            return;
        }
        spin_lock(&c->lock_word);
        if (c->committed_round == 0u) {
            c->committed_first_tag = s.tag;
            c->committed_first_exp = s.exp_idx;
#ifdef PRECAP_AWB_FIRST_KEPT
            /* V2 only. Publish BEFORE either immediate dispatch or FIFO admission.
             * The CC consumer can lag a new AP command. No dependence on cmd/epoch
             * after publication. V2 preflights/clears 64 identities after the
             * diagnostic ring, inside the same data page. The 21,248-byte
             * status ABI is unchanged. No J or foreign group member is edited. */
            _Static_assert(PRECAP_CTRL_VA + PRECAP_DATA_SIZE == 0x00111300u,
                           "CP VA of the first-kept ledger changed");
            if (s.exp_idx && c->evicted_round == s.exp_idx) {
                volatile uint32_t *t = (volatile uint32_t *)(PRECAP_CTRL_VA +
                    PRECAP_DATA_SIZE + 16u * (c->rsv_b8[0]++ & 63u));
                t[0] = 0u;
                __asm__ volatile("dmb ish" ::: "memory");
                t[1] = s.exp_idx;
                t[2] = s.gid;
                t[3] = s.tag;
                __asm__ volatile("dmb ish" ::: "memory");
                t[0] = s.j_ptr;
            }
#endif
        }
        spin_unlock(&c->lock_word);

        /* Admit to Gate 7 (returns 1 if immediate dispatch, 0 if queued in 500-node FIFO wait list) */
        uint32_t admitted = fn_admit(7u, s.w_ptr, 0u);
        if (admitted == 1u) {
            fn_prep(7u, s.w_ptr);
            fn_post(s.w_ptr);
            spin_lock(&c->lock_word);
            c->gate7_immed_cnt += 1u;
            spin_unlock(&c->lock_word);
        } else {
            spin_lock(&c->lock_word);
            c->gate7_queued_cnt += 1u;
            spin_unlock(&c->lock_word);
        }

        spin_lock(&c->lock_word);
        c->committed_round += 1u;
        c->committed_total += 1u;
        uint32_t rem = c->ring_count;
        spin_unlock(&c->lock_word);

        flushed += 1u;
        emit_diag(c, DIAG_COMMIT_ONE, s.gid, s.exp_idx, s.tag,
                  s.w_ptr, s.j_ptr, s.raw_h, s.meta_h, s.adtime,
                  rem, admitted, c->committed_round);
    }

    spin_lock(&c->lock_word);
    if (c->active_state != CP_ST_FAULT_FROZEN) {
        c->active_state = CP_ST_PASSTHRU;
    }
    c->draining = 0u;
    spin_unlock(&c->lock_word);

    if (flushed > 0u) {
        emit_diag(c, DIAG_COMMIT_DONE, c->active_gid, c->committed_first_exp,
                  c->committed_first_tag, 0u, 0u, 0u, 0u, 0u,
                  c->ring_count, flushed, c->evicted_round);
    }
    flush_range(PRECAP_CTRL_VA, 256u);
}

/* Cancel-drain all retained frames currently in the FIFO ring via CP eviction chain.
 * Caller runs STRICTLY on CPU 0 Mailbox 46 and MUST NOT hold c->lock_word.
 */
static void flush_ring_cancel(volatile PrecapCtrl *c) {
    if (!try_enter_drain(c))
        return;

    spin_lock(&c->lock_word);
    if (c->active_state != CP_ST_FAULT_FROZEN) {
        c->active_state = CP_ST_CANCELLING;
    }
    spin_unlock(&c->lock_word);

    PrecapSlot s;
    while (ring_pop_head(c, &s)) {
        if (evict_one_frame(c, &s, DIAG_CANCEL_ONE) != CP_ERR_NONE) {
            leave_drain(c);
            return;
        }
    }

    spin_lock(&c->lock_word);
    if (c->active_state != CP_ST_FAULT_FROZEN && c->ring_count == 0u) {
        c->active_state = CP_ST_IDLE;
    }
    c->draining = 0u;
    spin_unlock(&c->lock_word);
    flush_range(PRECAP_CTRL_VA, 256u);
}

/* Validate Phase A live-verified ILCE-1 4.00 Hi+ compressed RAW 6->7 frame invariants.
 * Fills out_slot and returns 0 on valid frame, or non-zero CP_ERR_* on guard reject.
 */
static uint32_t validate_and_extract_frame(
    volatile PrecapCtrl *c,
    uint32_t w_ptr,
    PrecapSlot *out_slot
) {
    if (!ptr_ok(w_ptr, 0x28u)) {
        (void)atomic_inc_return(&c->bad_ptr_cnt);
        return CP_ERR_BAD_PTR;
    }
    uint32_t j_ptr = rd_u32(w_ptr);
    if (!ptr_ok(j_ptr, 0x62F0u)) {
        (void)atomic_inc_return(&c->bad_ptr_cnt);
        return CP_ERR_BAD_PTR;
    }

    uint32_t wb_ptr    = rd_u32(j_ptr + 0x56C0u);
    uint32_t mask_62f0 = rd_u32(j_ptr + 0x62F0u);
    uint32_t j_5810    = rd_u32(j_ptr + 0x5810u);
    uint32_t raw_h     = rd_u32(j_ptr + 0x56F0u);
    uint32_t meta_h    = rd_u32(j_ptr + 0x5738u);
    uint32_t exp_idx   = rd_u32(j_ptr + 0x0208u);
    uint32_t gid       = rd_u32(j_ptr + 0x5804u);
    uint32_t tag       = rd_u32(j_ptr + 0x57ECu);
    uint32_t x_val     = (uint32_t)rd_u16(j_ptr + 0x0FCAu);

    if (wb_ptr != 0u)
        return CP_ERR_NONZERO_WB;
    if (mask_62f0 != 0x02C0u)
        return CP_ERR_UNEXPECTED_MASK;
    if (j_5810 != 0u)
        return CP_ERR_NONZERO_5810;
    if (raw_h == 0xFFFFFFFFu || meta_h == 0xFFFFFFFFu)
        return CP_ERR_MISSING_HANDLES;

    uint32_t adtime = 0u;
    uint32_t g_ptr = rd_u32(j_ptr + 0x56B8u);
    if (ptr_ok(g_ptr, 0x5EF8u)) {
        adtime = rd_u32(g_ptr + 0x5EF8u);
    } else {
        (void)atomic_inc_return(&c->bad_ptr_cnt);
    }

    uint32_t ts_lo = 0u, ts_hi = 0u;
    read_cntpct(&ts_lo, &ts_hi);

    out_slot->w_ptr     = w_ptr;
    out_slot->j_ptr     = j_ptr;
    out_slot->exp_idx   = exp_idx;
    out_slot->gid       = gid;
    out_slot->raw_h     = raw_h;
    out_slot->meta_h    = meta_h;
    out_slot->tag       = tag;
    out_slot->adtime    = adtime;
    out_slot->mask_62f0 = mask_62f0;
    out_slot->x_val     = x_val;
    out_slot->ts_lo     = ts_lo;
    out_slot->ts_hi     = ts_hi;
    out_slot->epoch     = c->active_epoch;
    out_slot->state     = 1u;
    out_slot->rsv[0]    = 0u;
    out_slot->rsv[1]    = 0u;
    return CP_ERR_NONE;
}

/* Hook 1 C entrypoint: CP VA 0x003EFB52 (CPU 0, Mailbox 46) */
uint32_t precap_on_stage(uint32_t next_stage, uint32_t w_ptr, uint32_t is_front, uint32_t old_stage) {
    (void)is_front;
    volatile PrecapCtrl *c = ctrl_ptr();
    if (c->magic != PRECAP_MAGIC)
        return PRECAP_TAIL_ORIG;

    uint32_t cpu_id = get_cpu_id();
    atomic_or(&c->cpu_mask, 1u << cpu_id);
    (void)atomic_inc_return(&c->stage_all_cnt);

    /* Fast path (P0-2 fix): filter non-6->7 BEFORE any ring inspection/drain!
     * Phase A proved 0x003EFB52 runs on CPU 0/2/3 (cpu_mask=0xd), whereas 6->7
     * runs strictly on CPU 0 Mailbox 46. Returning immediately here prevents CPU 3
     * from ever racing CPU 0 on ring pops, Q0 tickets, or Gate 7 FIFO order.
     */
    if (old_stage != 6u || next_stage != 7u)
        return PRECAP_TAIL_ORIG;

    __asm__ volatile("dmb ish" ::: "memory");
    uint32_t cmd = c->cmd_mode;

    (void)atomic_inc_return(&c->stage67_cnt);

    if (c->active_state == CP_ST_FAULT_FROZEN)
        return PRECAP_TAIL_ORIG;

    if (cmd == CP_CMD_BYPASS) {
        if (c->ring_count > 0u) {
            flush_ring_cancel(c);
        }
        if (c->ring_count == 0u && c->active_state != CP_ST_FAULT_FROZEN) {
            spin_lock(&c->lock_word);
            c->active_state = CP_ST_IDLE;
            c->active_gid   = 0u;
            spin_unlock(&c->lock_word);
            flush_range(PRECAP_CTRL_VA, 256u);
        }
        return PRECAP_TAIL_ORIG;
    }

    if (cmd == CP_CMD_COMMIT) {
        if (c->ring_count > 0u) {
            flush_ring_commit(c);
        }
        if (c->active_state != CP_ST_FAULT_FROZEN) {
            spin_lock(&c->lock_word);
            c->active_state = CP_ST_PASSTHRU;
            c->passthru_round += 1u;
            c->passthru_total += 1u;
            spin_unlock(&c->lock_word);
            flush_range(PRECAP_CTRL_VA, 256u);
        }
        return PRECAP_TAIL_ORIG;
    }

    if (cmd == CP_CMD_CANCEL) {
        /* Phase B v1.5.1 fix: if user released S1 rapidly BEFORE frame 0 of the new
         * round reached 6->7 under CP_CMD_HOLD, active_epoch/active_gid still held
         * the PREVIOUS round's gid! Reset active_gid=0 on new cmd_epoch so frame 0
         * of the rapidly-cancelled round is 100% evicted at 6->7 (never escapes as
         * an orphan ev9 to unhooked stock SSR!). */
        uint32_t want_ep = c->cmd_epoch;
        if (want_ep != c->active_epoch) {
            if (c->ring_count > 0u) {
                flush_ring_cancel(c);
                if (c->active_state == CP_ST_FAULT_FROZEN)
                    return PRECAP_TAIL_ORIG;
            }
            spin_lock(&c->lock_word);
            c->active_epoch        = want_ep;
            c->active_gid          = 0u;
            c->active_state        = CP_ST_CANCELLING;
            c->held_round          = 0u;
            c->evicted_round       = 0u;
            c->committed_round     = 0u;
            c->passthru_round      = 0u;
            c->cancelled_round     = 0u;
            c->committed_first_tag = 0u;
            c->committed_first_exp = 0u;
            c->drain_posted        = 0u;
            spin_unlock(&c->lock_word);
        } else if (c->ring_count > 0u) {
            flush_ring_cancel(c);
        }
        /* Evict trailing frames belonging to the cancelled group so 0 frames reach Stage 7 */
        PrecapSlot trail;
        uint32_t vrc = validate_and_extract_frame(c, w_ptr, &trail);
        if (vrc == CP_ERR_NONE) {
            if (c->active_gid == 0u) {
                c->active_gid = trail.gid;
            }
            if (trail.gid == c->active_gid) {
                if (evict_one_frame(c, &trail, DIAG_CANCEL_TRAIL) == CP_ERR_NONE) {
                    return PRECAP_RET_HELD; /* Stock 0x003EFB56 jumps to 0x00A01270(6) to pump Gate 6 */
                }
            }
        }
        return PRECAP_TAIL_ORIG;
    }

    /* cmd == CP_CMD_HOLD */
    uint32_t want_epoch = c->cmd_epoch;
    if (want_epoch != c->active_epoch) {
        if (c->ring_count > 0u) {
            flush_ring_cancel(c);
            if (c->active_state == CP_ST_FAULT_FROZEN)
                return PRECAP_TAIL_ORIG;
        }
        spin_lock(&c->lock_word);
        c->active_epoch        = want_epoch;
        c->active_gid          = 0u;
        c->active_state        = CP_ST_HOLDING;
        c->held_round          = 0u;
        c->evicted_round       = 0u;
        c->committed_round     = 0u;
        c->passthru_round      = 0u;
        c->cancelled_round     = 0u;
        c->committed_first_tag = 0u;
        c->committed_first_exp = 0u;
        c->drain_posted        = 0u;
        spin_unlock(&c->lock_word);
    }

    PrecapSlot cur;
    uint32_t vrc = validate_and_extract_frame(c, w_ptr, &cur);
    if (vrc != CP_ERR_NONE) {
        (void)atomic_inc_return(&c->guard_bypass_cnt);
        c->last_err_code = vrc;
        c->last_err_detail = w_ptr;
        emit_diag(c, DIAG_GUARD_BYPASS, 0u, 0u, 0u, w_ptr, 0u, 0u, 0u, 0u, c->ring_count, vrc, 0u);
        flush_range(PRECAP_CTRL_VA, 256u);
        return PRECAP_TAIL_ORIG;
    }

    /* Bind or verify active group ID */
    if (c->active_gid == 0u) {
        c->active_gid = cur.gid;
    } else if (cur.gid != c->active_gid) {
        (void)atomic_inc_return(&c->guard_bypass_cnt);
        c->last_err_code = CP_ERR_GID_MISMATCH;
        c->last_err_detail = cur.gid;
        emit_diag(c, DIAG_GUARD_BYPASS, cur.gid, cur.exp_idx, cur.tag,
                  cur.w_ptr, cur.j_ptr, cur.raw_h, cur.meta_h, cur.adtime,
                  c->ring_count, CP_ERR_GID_MISMATCH, c->active_gid);
        flush_range(PRECAP_CTRL_VA, 256u);
        return PRECAP_TAIL_ORIG;
    }

    /* Push into 72-slot FIFO ring */
    spin_lock(&c->lock_word);
    if (c->ring_count >= PRECAP_RING_CAP) {
        spin_unlock(&c->lock_word);
        record_fault(c, CP_ERR_RING_FULL, c->ring_count, &cur);
        return PRECAP_TAIL_ORIG;
    }
    uint32_t tail = c->ring_head + c->ring_count;
    if (tail >= PRECAP_RING_CAP) tail -= PRECAP_RING_CAP;
    volatile PrecapSlot *dst = slot_ptr(tail);
    const uint32_t *src_w = (const uint32_t *)&cur;
    volatile uint32_t *dst_w = (volatile uint32_t *)dst;
    for (uint32_t i = 0; i < 16u; ++i) dst_w[i] = src_w[i];

    c->ring_count += 1u;
    c->held_round += 1u;
    if (c->ring_count > c->ring_peak)
        c->ring_peak = c->ring_count;
    c->active_state = CP_ST_HOLDING;
    uint32_t cnt_after_push = c->ring_count;
    spin_unlock(&c->lock_word);

    flush_range(PRECAP_RING_VA + tail * 64u, 64u);
    emit_diag(c, DIAG_HOLD_PUSH, cur.gid, cur.exp_idx, cur.tag,
              cur.w_ptr, cur.j_ptr, cur.raw_h, cur.meta_h, cur.adtime,
              cnt_after_push, cur.x_val, cur.mask_62f0);

    /* Clamp K to [1, PRECAP_MAX_K=36] and evict oldest frame(s) by time window (CNTPCT 2.00 MHz)
     * and/or hard K ceiling. Always keep at least the newest frame (ring_count > 1u).
     */
    uint32_t k = c->target_k;
    if (k < 1u) k = PRECAP_DEFAULT_K;
    if (k > PRECAP_MAX_K) k = PRECAP_MAX_K;

    uint32_t flags = c->cmd_flags;
    uint32_t win_ms = PRECAP_CMD_FLAGS_WIN_MS(flags);
    uint64_t win_ticks = 0ull;
    if ((flags & CP_FLAG_TIME_WINDOW) != 0u && win_ms > 0u) {
        if (win_ms < 50u) win_ms = 50u;
        if (win_ms > 2000u) win_ms = 2000u;
        win_ticks = (uint64_t)win_ms * (uint64_t)PRECAP_CNTPCT_TICKS_PER_MS;
    }
    uint64_t cur_ts = ((uint64_t)cur.ts_hi << 32) | (uint64_t)cur.ts_lo;

    while (c->ring_count > 1u) {
        int over_k = (c->ring_count > k) ? 1 : 0;
        int over_age = 0;
        if (win_ticks > 0ull) {
            volatile PrecapSlot *hs = slot_ptr(c->ring_head);
            uint64_t head_ts = ((uint64_t)hs->ts_hi << 32) | (uint64_t)hs->ts_lo;
            if (cur_ts >= head_ts && (cur_ts - head_ts) > win_ticks) {
                over_age = 1;
            }
        }
        if (!over_k && !over_age)
            break;
        PrecapSlot old_s;
        if (!ring_pop_head(c, &old_s))
            break;
        if (evict_one_frame(c, &old_s, DIAG_EVICT_OK) != CP_ERR_NONE)
            break;
    }

    flush_range(PRECAP_CTRL_VA, 256u);
    return PRECAP_RET_HELD;
}

/* Hook 2 C entrypoint: CP VA 0x003EC832 (LastDetectionEnd, CPU 2) */
void precap_on_lde(uint32_t gid, uint32_t send_1016, uint32_t auto_clear_bb) {
    volatile PrecapCtrl *c = ctrl_ptr();
    if (c->magic != PRECAP_MAGIC)
        return;

    uint32_t cpu_id = get_cpu_id();
    atomic_or(&c->cpu_mask, 1u << cpu_id);
    (void)atomic_inc_return(&c->lde_cnt);
    c->lde_last_gid = gid;
    c->lde_last_flags = ((send_1016 & 0xFFu) << 8u) | (auto_clear_bb & 0xFFu);

    int need_post = 0;
    spin_lock(&c->lock_word);
    if (c->active_epoch != 0u && (c->active_gid == 0u || c->active_gid == gid)) {
        c->lde_seen_epoch = c->active_epoch;
    }
    if (c->ring_count > 0u && c->active_state != CP_ST_FAULT_FROZEN && c->drain_posted == 0u) {
        c->drain_posted = 1u;
        need_post = 1;
    }
    uint32_t rc_snap = c->ring_count;
    spin_unlock(&c->lock_word);

    emit_diag(c, DIAG_LDE_SEEN, gid, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
              rc_snap, c->lde_last_flags, (uint32_t)need_post);

    if (need_post) {
        /* Post async drain callback onto CPU 0 Mailbox 46 (0x014A7818) via 0x0046E420 */
        uint32_t desc[5];
        desc[0] = CP_VA_MBOX_THUNK_1ARG;
        desc[1] = 0u;
        desc[2] = PRECAP_STUB_DRAIN_VA | 1u;
        desc[3] = 0u;
        desc[4] = 0u;
        fn_mbox_post_t fn_post = (fn_mbox_post_t)(CP_FN_MBOX_POST_VA | 1u);
        (void)fn_post(CP_VA_MBOX46_OBJ, desc, c->active_epoch, 0u);
        (void)atomic_inc_return(&c->drain_post_cnt);
    }

    flush_range(PRECAP_CTRL_VA, 256u);
}

/* Mailbox-46 (CPU 0) async drain callback: guarantees 0 leaked frames even if 0 trailing 6->7 arrive */
void precap_drain_task(uint32_t epoch_arg) {
    volatile PrecapCtrl *c = ctrl_ptr();
    if (c->magic != PRECAP_MAGIC)
        return;

    uint32_t cpu_id = get_cpu_id();
    atomic_or(&c->cpu_mask, 1u << cpu_id);
    (void)atomic_inc_return(&c->drain_run_cnt);

    spin_lock(&c->lock_word);
    c->drain_posted = 0u;
    uint32_t st  = c->active_state;
    uint32_t cmd = c->cmd_mode;
    uint32_t rc  = c->ring_count;
    uint32_t lde_ep = c->lde_seen_epoch;
    uint32_t act_ep = c->active_epoch;
    spin_unlock(&c->lock_word);

    emit_diag(c, DIAG_DRAIN_TASK, c->active_gid, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
              rc, epoch_arg, cmd);

    if (st == CP_ST_FAULT_FROZEN || rc == 0u) {
        flush_range(PRECAP_CTRL_VA, 256u);
        return;
    }

    if (cmd == CP_CMD_COMMIT) {
        flush_ring_commit(c);
    } else if (cmd == CP_CMD_CANCEL || cmd == CP_CMD_BYPASS ||
               (cmd == CP_CMD_HOLD && lde_ep != 0u && lde_ep == act_ep)) {
        /* Autonomous CP group end during HOLD or explicit CANCEL -> evict cleanly so 0 frames leak */
        flush_ring_cancel(c);
    }
    flush_range(PRECAP_CTRL_VA, 256u);
}
