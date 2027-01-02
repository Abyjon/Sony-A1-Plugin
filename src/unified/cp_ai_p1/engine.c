/*
 * ILCE-1 (gen-1) official 4.00 — Track A-v9 Single-Page 9-Hook CP Cortex-A9 Thumb-2 Engine
 * Compiled with -Os -fno-strict-aliasing -mno-unaligned-access (ZERO VFP/NEON/CNTFRQ/div, <= 4096 B).
 *
 *   H1 (0x00287406) & H7 (0x0028741C): Passive 60 Hz L0/L1 history + stock eye/human + RT snapshot
 *   H2 (0x0074AAC4): Zero-latch single-window 64x64 mode=4 eye-search redirect (normal AF-C only)
 *   H3 (0x008D4400) & H4 (0x008D441C): Virtual Ring2 shadow-slot Active AF drive (normal AF-C only)
 *   H5 (0x008D4510) & H6 (0x008D4524): Virtual HumanRing shadow-slot Active AF drive (normal AF-C only)
 *   H8 (0x00379D78) & H9 (0x00302BAC): Real-Time Tracking (O+44==0, CP V+06==1 <-> AP trk_exec=3)
 *       output-only AF + Yc tracking box correction with strict M+0x818 isolation,
 *       0-tick real-eye priority (ignores SUPPRESS_STOCK), and ZERO mutation of stock tracking state!
 */

#include <stdint.h>
#include "p1_step3_abi.h"

#pragma clang attribute push (__attribute__((minsize)), apply_to = function)
#define Q_PROXY_VA           0x012F31BCu
#define CP_VA_MIN            0x00100000u
#define CP_VA_MAX            0xD8000000u

/* Verified ILCE-1 4.00 Real-Time Tracking CP VAs (Codex 7.599 / 7.603) */
#define RT_MASTER_VA         0x0117E6E0u
#define RT_MODE_OFF          0x0818u      /* PID_SET_AF_AREA (0x4022): 0=Wide/Zone/Spot, 1=Tracking */
#define RT_S1_LATCH_VA       0x013442E0u
#define RT_OBJ_RING_VA       0x01349F30u  /* ObjectData ring (8 slots x 92 B, idx @ +0x2E4) */
#define RT_EYE_AUX_VA        0x01348530u  /* Aux eye ring (8 slots x 152 B, idx @ +0x4C4) */
#define RT_X_RING_VA         0x01178958u  /* FC/X snapshot ring (4 slots x 2032 B, idx @ 0x012EBEC8) */
#define RT_X_IDX_VA          0x012EBEC8u
#define RT_DIMS_STILL        0x01AA0280u  /* 640x426 still mode exact packed dims */

#define HDR ((P1S3Header *)(uintptr_t)P1S3_HDR_VA)
#define NI  __attribute__((noinline))

static inline uint32_t rd32(uint32_t va) { return *(const volatile uint32_t *)(uintptr_t)va; }
static inline uint16_t rd16(uint32_t va) { return *(const volatile uint16_t *)(uintptr_t)va; }
static inline uint8_t  rd8(uint32_t va)  { return *(const volatile uint8_t *)(uintptr_t)va; }
static inline void     wr32(uint32_t va, uint32_t v) { *(volatile uint32_t *)(uintptr_t)va = v; }
static inline void     wr8(uint32_t va, uint8_t v)   { *(volatile uint8_t *)(uintptr_t)va = v; }

static NI int va_ok(uint32_t va, uint32_t align_mask) {
    return (va >= CP_VA_MIN && va < CP_VA_MAX && (va & align_mask) == 0u);
}

static inline uint32_t get_cpu_id(void) {
    uint32_t mpidr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
    return mpidr & 3u;
}

static inline uint64_t read_cntpct(void) {
    uint32_t lo, hi;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo), "=r"(hi));
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

static inline void dmb_sy(void) {
    __asm__ volatile("dmb sy" ::: "memory");
}

static inline void dccmvac_range(uint32_t va, uint32_t len) {
    uint32_t p = va & ~31u;
    uint32_t end = va + len;
    while (p < end) {
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(p) : "memory");
        p += 32u;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

/* All call sites use word-aligned storage and whole words. */
typedef uint32_t word_alias __attribute__((may_alias));
static NI void copy_bytes(void *dst,const void *src,uint32_t n) {
    word_alias *d=dst; const word_alias *s=src;
    for (; n>=4; n-=4) *d++=*s++;
}
static __attribute__((always_inline)) inline void zero_bytes(void *dst,uint32_t n) {
    word_alias *d=dst;
    for (; n>=4; n-=4) *d++=0;
}

static void wr_rect(uint32_t a, uint32_t x, uint32_t y, uint32_t r, uint32_t b) {
    wr32(a, x); wr32(a + 4u, y); wr32(a + 8u, r); wr32(a + 12u, b);
}

static inline int sec_eye_busy(uint32_t i) {
    return (i >= 4u) || (rd32(P1S3_SEC_EYE_BASE_VA + i * 144u + 28u) != 0u);
}

/* Read REAL stock Bird/Animal Ring2 + secondary 0x012EBED4 + HumanRing (never reads virtual shadows!) */
static void read_real_stock_state(P1S3StockState *out) {
    zero_bytes(out, sizeof(*out));
    out->valid = 1u;

    uint32_t r2_idx = rd32(P1S3_RING2_BASE_VA + P1S3_RING2_IDX_OFF);
    out->r2_idx = r2_idx;
    if (r2_idx < 8u) {
        uint32_t slot = P1S3_RING2_BASE_VA + 4u + r2_idx * P1S3_RING2_STRIDE;
        uint32_t v14 = rd32(slot + 0x14u);
        uint32_t v18 = rd32(slot + 0x18u);
        if (v14 != 0u || v18 != 0u) {
            out->ring2_valid = (v14 != 0u) ? v14 : v18;
            out->eye_rect[0] = (int32_t)rd32(slot + 0x20u);
            out->eye_rect[1] = (int32_t)rd32(slot + 0x24u);
            out->eye_rect[2] = (int32_t)rd32(slot + 0x28u);
            out->eye_rect[3] = (int32_t)rd32(slot + 0x2Cu);
        }
    } else {
        out->ring2_valid = 0xFFFFFFFFu;
    }

    uint32_t s_idx = rd32(P1S3_SEC_EYE_IDX_VA);
    out->sec_eye_valid = (s_idx < 4u) ? rd32(P1S3_SEC_EYE_BASE_VA + s_idx * 0x90u + 0x1Cu) : 0xFFFFFFFFu;

    uint32_t hu_idx = rd32(P1S3_HUMAN_BASE_VA + P1S3_HUMAN_IDX_OFF);
    out->hu_idx = hu_idx;
    if (hu_idx < 8u) {
        uint32_t hslot = P1S3_HUMAN_BASE_VA + 4u + hu_idx * P1S3_HUMAN_STRIDE;
        uint32_t h24 = rd32(hslot + 0x24u);
        uint32_t h28 = rd32(hslot + 0x28u);
        uint8_t  h26d = rd8(hslot + 0x26Du);
        if (h24 != 0u || h28 != 0u || h26d != 0u) {
            out->human_valid = (h24 != 0u) ? h24 : (h28 != 0u ? h28 : 1u);
            out->human_rect[0] = (int32_t)rd32(hslot + 0x30u);
            out->human_rect[1] = (int32_t)rd32(hslot + 0x34u);
            out->human_rect[2] = (int32_t)rd32(hslot + 0x38u);
            out->human_rect[3] = (int32_t)rd32(hslot + 0x3Cu);
        }
    } else {
        out->human_valid = 0xFFFFFFFFu;
    }

    out->eye_clear   = (out->ring2_valid == 0u && out->sec_eye_valid == 0u) ? 1u : 0u;
    out->human_clear = (out->human_valid == 0u) ? 1u : 0u;
}

static NI uint32_t read_stable_proposal(P1S3Proposal *out) {
    for (uint32_t tries=0; tries<2; ++tries) {
        uint32_t c=rd32(P1S3_PUB_VA);
        if (c<2) return 0;
        dmb_sy();
        copy_bytes(out,(const void *)(uintptr_t)(P1S3_PROP_VA+(c&1u)*P1S3_PROP_SIZE),sizeof(*out));
        dmb_sy();
        if (rd32(P1S3_PUB_VA)==c && out->seq_guard==(c&~1u)) return c;
    }
    return 0;
}

static NI int check_proposal_fresh(const P1S3Header *hdr, const P1S3Proposal *prop, uint64_t now_tick) {
    if (prop->moni_seq == 0u || prop->capture_tick == 0ull) return 0;
    uint32_t cur_seq = hdr->moni_total;
    uint32_t rt=prop->flags&P1S3_PF_RT;
    uint32_t limit=rt ? ((prop->flags&P1S3_PF_STEADY)?12u:P1S3_MAX_FRAME_AGE) : P1S3_WIDE_FRAMES;
    if (cur_seq < prop->moni_seq || (cur_seq - prop->moni_seq) > limit) return 0;
    /* Monotonic 2 MHz hardware counter. Reject a time in the future,
     * including wrap; subtracting first lets Thumb reuse the borrow. */
    uint64_t age=now_tick-prop->capture_tick;
    return age<=(rt?P1S3_MAX_TICK_AGE:P1S3_WIDE_TICKS) && age<=now_tick;
}

/* Real-Time Tracking gating (Codex 7.603 verified: MASTER+0x818 isolates Tracking vs Wide/Zone/Spot) */
static int rt_mode(void) {
    return (rd32(RT_MASTER_VA + RT_MODE_OFF) == 1u) && (rd32(RT_S1_LATCH_VA) == 1u);
}

static NI int rt_active(void) {
    if (!rt_mode()) return 0;
    uint32_t a = rd32(0x01181048u);
    uint32_t i = rd8(0x012F3260u);
    return (a - 0x00100000u <= 0x016FF000u) && ((a & 3u) == 0u) &&
           (rd32(a + RT_MODE_OFF) == 1u) && (i < 2u) &&
           (rd8(0x012F3264u + i * 328u + 6u) == 1u);
}

static __attribute__((always_inline)) inline int rt_stock_eye_busy(void) {
    P1S3StockState s;
    read_real_stock_state(&s);
    uint32_t ei = rd32(RT_EYE_AUX_VA + 0x4C4u);
    return !s.eye_clear || !s.human_clear || ei > 7u ||
           rd32(RT_EYE_AUX_VA + 0x24u + 152u * ei) != 0u ||
           rd32(RT_EYE_AUX_VA + 0x6Cu + 152u * ei) != 0u ||
           sec_eye_busy(rd32(P1S3_SEC_EYE_IDX_VA + 4u));
}

/* Publish 60 Hz RT state + stock tracker box center into P1S3Header.rt (flushed by H1/H7!) */
static NI void rt_observe(P1S3Header *hdr, uint32_t seq) {
    hdr->rt.rt_area_mode = (rd32(RT_MASTER_VA + RT_MODE_OFF) == 1u) ? 1u : 0u;
    hdr->rt.rt_stock_id = 0u;
    hdr->rt_stock_type = 0u;
    if (!rt_active()) {
        hdr->rt.af_ticket = 0u;
        hdr->rt.rt_active = 0u;
        hdr->rt.cp_generation = 0u;
        wr32((uintptr_t)&hdr->rt.raw_w,0u);
        return;
    }
    /* Never associate a stale object after a missing/invalid stock observation. */
    hdr->rt.rt_active = 1u;
    if (!hdr->rt.cp_generation) { hdr->rt.af_ticket=0; hdr->rt.cp_generation=seq; }

    uint32_t oi = rd32(RT_OBJ_RING_VA + 0x2E4u);
    if (oi <= 7u) {
        uint32_t o = RT_OBJ_RING_VA + 4u + oi * 92u;
        if (rd32(o + 16u) == RT_DIMS_STILL && rd32(o + 68u) == 0u && rd8(o + 65u) == 1u) {
            uint32_t rx = rd16(o + 24u), ry = rd16(o + 26u);
            uint32_t rw = rd16(o + 28u), rh = rd16(o + 30u);
            hdr->quality_1516 = rd32(o + 20u);
            hdr->quality_48 = rd8(o + 72u);
            hdr->rt_stock_type = rd32(o + 80u);
            hdr->rt.rt_stock_id = rd32(o + 84u);
            hdr->rt.raw_x = (uint16_t)(rx + (rw >> 1));
            hdr->rt.raw_y = (uint16_t)(ry + (rh >> 1));
            hdr->rt.raw_w = (uint16_t)rw;
            hdr->rt.raw_h = (uint16_t)rh;
        }
    }
}

/* H1 (0x00287406) & H7 (0x0028741C): Passive read-only H_MONI frame & stock capture */
void p1s3_on_moni(uint32_t fc_obj, uint32_t pyr_va) {
    P1S3Header *hdr = HDR;
    if (hdr->magic != P1S3_MAGIC) return;

    hdr->cpu_mask |= (1u << get_cpu_id());

    if (!va_ok(fc_obj, 3u) || !va_ok(pyr_va, 3u)) {
        hdr->bad_ptr_cnt++;
        dccmvac_range(P1S3_HDR_VA, 64u);
        return;
    }

    uint32_t is_movie = 0u;
    uint32_t qp = rd32(Q_PROXY_VA);
    if (va_ok(qp, 3u)) is_movie = (rd32(qp + 0x3Cu) == 0u) ? 1u : 0u;

    uint64_t tick = read_cntpct();
    uint32_t seq = hdr->moni_total + 1u;

    P1S3HistSlot s;
    s.pad0=s.pad1=0;
    s.seq          = seq;
    s.is_movie     = is_movie;
    s.capture_tick = tick;

    uint32_t d0 = pyr_va;
    s.l0_phys   = ((uint64_t)rd32(d0 + 4u) << 32) | (uint64_t)rd32(d0 + 0u);
    uint32_t wh0=rd32(d0+8u);
    s.l0_w=(uint16_t)wh0;
    s.l0_h=(uint16_t)(wh0>>16);
    s.l0_stride = rd16(d0 + 12u);

    uint32_t d1 = pyr_va + 16u;
    s.l1_phys   = ((uint64_t)rd32(d1 + 4u) << 32) | (uint64_t)rd32(d1 + 0u);
    uint32_t wh1=rd32(d1+8u);
    s.l1_w=(uint16_t)wh1;
    s.l1_h=(uint16_t)(wh1>>16);
    s.l1_stride = rd16(d1 + 12u);

    P1S3StockState st;
    read_real_stock_state(&st);
    uint32_t prev_clear = hdr->stock.eye_clear;

    rt_observe(hdr, seq);
    if ((!st.eye_clear || !st.human_clear) && !(hdr->ticket_type & 0x10000u)) hdr->rt.af_ticket=0;
    hdr->moni_total = seq;
    ++*(is_movie?&hdr->moni_movie:&hdr->moni_still);

    if (st.eye_clear) {
        hdr->eye_clear_hits++;
    } else {
        hdr->eye_active_hits++;
        if (prev_clear && hdr->last_guide_seq != 0u &&
            seq >= hdr->last_guide_seq && (seq - hdr->last_guide_seq) <= 12u) {
            hdr->eye_locked_after_guide++;
            hdr->last_guide_seq = 0u;
        }
    }
    if (!st.human_clear) hdr->human_active_hits++;

    copy_bytes(&hdr->latest, &s, sizeof(P1S3HistSlot));
    copy_bytes(&hdr->stock, &st, sizeof(P1S3StockState));
    copy_bytes(&hdr->hist[seq & (P1S3_HIST_SLOTS - 1u)], &s, sizeof(P1S3HistSlot));
    dmb_sy();
    dccmvac_range(P1S3_HDR_VA, P1S3_HDR_SIZE);
}

/* H2 (0x0074AAC4): Zero-latch pre-submission single-window search guidance (bypassed in RT S1) */
void p1s3_on_guide(uint32_t driver, uint32_t count, uint32_t batch_va, uint32_t built) {
    P1S3Header *hdr = HDR;
    if (hdr->magic != P1S3_MAGIC || rt_mode()) return;

    hdr->last_driver_ptr = driver;

    if (!va_ok(driver, 3u) || !va_ok(batch_va, 3u)) {
        hdr->bad_ptr_cnt++;
        return;
    }
    if (count == 0u || count > 5u || count != built) return;

    volatile uint32_t *batch = (volatile uint32_t *)(uintptr_t)batch_va;
    uint32_t has_mode4 = 0u;
    volatile uint32_t *pick[2]={0,0};

    for (uint32_t i = 0; i < count; ++i) {
        volatile uint32_t *q = batch + 24u * i;
        if (q[22] != 4u) continue;
        has_mode4 = 1u;
        if (q[19] != 0x00400040u || (q[20] & 0xFFFFu) != 0u) continue;
        uint32_t lvl = q[23] & 0xFFu;
        if (lvl < 2u) {
            (&hdr->guide_l0_seen)[lvl]++;
            if (!pick[lvl]) pick[lvl] = q;
        }
    }

    if (!has_mode4) return;
    hdr->guide_mode4_batches++;

    P1S3StockState st;
    read_real_stock_state(&st);
    if (!st.eye_clear) {
        hdr->guide_yield_eye++;
        return;
    }

    P1S3Proposal prop;
    if (!read_stable_proposal(&prop) ||
        (prop.flags & (P1S3_PF_RT | P1S3_PF_GUIDE_EN)) != P1S3_PF_GUIDE_EN ||
        prop.guide_valid == 0u) {
        hdr->guide_no_prop++;
        return;
    }

    if (!check_proposal_fresh(hdr, &prop, read_cntpct())) {
        hdr->guide_stale++;
        return;
    }

    volatile uint32_t *q=pick[0]?pick[0]:pick[1];
    uint32_t hx = (uint32_t)prop.guide_l1_x, hy = (uint32_t)prop.guide_l1_y;
    if (!q || hx >= 320u || hy >= 240u) goto no_match;

    uint32_t lvl = q[23] & 0xFFu;
    uint32_t dims=q[4], q_w=(uint16_t)dims, q_h=dims>>16;
    if (q_w < 160u || q_w > 1280u || q_h < 120u || q_h > 960u) {
    no_match:
        hdr->guide_no_match++;
        return;
    }

    uint32_t cx = hx << !lvl, cy = hy << !lvl;
    if (cx < 32u) cx = 32u;
    if (cy < 32u) cy = 32u;
    if (cx > q_w - 32u) cx = q_w - 32u;
    if (cy > q_h - 32u) cy = q_h - 32u;

    q[18] = (cx & 0xFFFFu) | ((cy & 0xFFFFu) << 16);
    dmb_sy();

    ++*(lvl?&hdr->guide_applied_l1:&hdr->guide_applied_l0);
    hdr->last_guide_x = cx;
    hdr->last_guide_y = cy;
    hdr->last_guide_seq = hdr->moni_total;
}

/* H3-H6: Virtual Ring2 & HumanRing shadow-slot filters (100% bypassed during RT S1!) */
static NI uint32_t filter_ring(uint32_t real, uint32_t human) {
    P1S3Header *h = HDR;
    P1S3Proposal p __attribute__((aligned(8)));
    if (h->magic != P1S3_MAGIC || !va_ok(real, 3u) || rt_mode()) return real;
    ++*(human?&h->af_hu_calls:&h->af_r2_calls);
    if (!read_stable_proposal(&p) || (p.flags & (P1S3_PF_RT | P1S3_PF_AF_EN)) != P1S3_PF_AF_EN ||
        !(p.flags & (human ? P1S3_PF_RING_HUMAN : P1S3_PF_RING_BIRD_ANIM)) || !p.af_kind) {
        return real;
    }
    uint32_t adj = human ? 16u : 0u;
    if (!(p.flags&P1S3_PF_OVERRIDE_STOCK)) { /* default stock priority */
        uint32_t k = rd32(P1S3_SEC_EYE_IDX_VA);
        if (rd32(real + adj + 20u) || rd32(real + adj + 24u) ||
            (human ? rd8(real + 0x26Du) : (k < 4u && sec_eye_busy(k)))) {
            ++*(human?&h->af_hu_yield_human:&h->af_r2_yield_eye);
            return real;
        }
    }
    uint64_t query=read_cntpct();
    if (!check_proposal_fresh(h, &p, query)) {
        ++*(human?&h->af_hu_stale:&h->af_r2_stale);
        return real;
    }
    uint32_t w = p.ref_l0_w, t = p.ref_l0_h;
    uint32_t x = p.af_x0, y = p.af_y0, r = p.af_x1, b = p.af_y1;
    if (w - 320u > 960u) w = 640u;
    if (t - 240u > 720u) t = 426u;
    uint32_t cx = p.af_cx, cy = p.af_cy;
    /* Bounded causal lead at the consumer. Never wait for the AP. */
    uint32_t dt=(uint32_t)(query-p.capture_tick);
    int n=0;
    while (n<4 && dt*3u>=(uint32_t)(n+1)*50000u-2u) ++n;
    int dx=n*p.step_x, dy=n*p.step_y;
    if ((unsigned)(dx+14)<=28 && (unsigned)(dy+14)<=28) {
        x+=dx; r+=dx; cx+=dx;
        y+=dy; b+=dy; cy+=dy;
    }
    if (cx >= w || cy >= t || r <= x || b <= y || r > w || b > t) return real;

    volatile uint32_t *toggle=human?&h->af_virt_hu_toggle:&h->af_virt_r2_toggle;
    uint32_t idx=*toggle&1;
    *toggle=idx^1;
    uint32_t a = human ? (P1S3_VIRT_HU_VA + 688u * idx) : (P1S3_VIRT_R2_VA + 192u * idx);
    uint32_t sz = human ? 676u : 188u;
    zero_bytes((void *)(uintptr_t)a, sz);
    copy_bytes((void *)(uintptr_t)a, (const void *)(uintptr_t)real, 16u + adj);
    copy_bytes((void *)(uintptr_t)(a + sz - 8u), (const void *)(uintptr_t)(real + sz - 8u), 8u);

    __asm__ volatile("" : "+r"(a)); /* share the computed shadow address */
    uint32_t z = a + adj, sc = p.af_score ? p.af_score : 95u;
    wr32(z + 16u, w | (t << 16));
    wr32(z + 20u, 1u);
    wr32(z + 24u, 1u);
    wr32(z + 28u, sc);
    wr_rect(z + 32u, x, y, r, b);
    wr32(z + 56u, 1u);
    wr32(z + 60u, 257u);
    wr32(z + 64u, cx); wr32(z + 68u, cy);
    wr32(z + 80u, cx); wr32(z + 84u, cy);
    if (human) {
        wr8(a + 67u, 1u); wr8(a + 114u, 1u); wr8(a + 621u, 1u);
        wr32(a + 624u, sc);
        wr_rect(a + 628u, x, y, r, b);
        h->af_hu_injected++;
    } else {
        wr_rect(a + 96u, x, y, r, b);
        wr_rect(a + 128u, x, y, r, b);
        wr32(a + 164u, cx); wr32(a + 168u, cy);
        wr8(a + 172u, 1u); wr8(a + 176u, 1u);
        h->af_r2_injected++;
    }
    h->wide_guard=p.seq_guard;
    h->af_last_kind = p.af_kind;
    h->af_last_cx = cx; h->af_last_cy = cy;
    h->af_last_w = r - x; h->af_last_h = b - y;
    dmb_sy();
    return a;
}

uint32_t p1s3_filter_ring2(uint32_t a)  { return filter_ring(a, 0u); }
uint32_t p1s3_filter_human(uint32_t a)  { return filter_ring(a, 1u); }
/* P0: Ring2/HumanRing have exactly 8 slots. Mask the stock 3-bit ring index so a
 * torn/out-of-range counter can never derive a slot pointer outside the real ring. */
uint32_t p1s3_get_ring2_latest(void) {
    uint32_t i = rd32(P1S3_RING2_BASE_VA + P1S3_RING2_IDX_OFF) & 7u;
    return filter_ring(P1S3_RING2_BASE_VA + 4u + 188u * i, 0u);
}
uint32_t p1s3_get_human_latest(void) {
    uint32_t i = rd32(P1S3_HUMAN_BASE_VA + P1S3_HUMAN_IDX_OFF) & 7u;
    return filter_ring(P1S3_HUMAN_BASE_VA + 4u + 676u * i, 1u);
}

/* Return packed XYWH, or zero for bypass or H8 native containment. */
/* Offsets in diag[lane] are stable even when a lane has never been used. */
enum { D_ENTER=1,D_CONTEXT,D_INACTIVE,D_TORN,D_PERMIT,D_AGE,D_BOX,
       D_SOURCE,D_FLAGS,D_ID,D_TICKET,D_EYE,D_RACE,D_OK,D_POINTER };
static NI void mark(unsigned lane,unsigned why) {
    volatile uint32_t *p=HDR->diag[lane];
    p[why]++;
    p[0]|=1u<<why;
}
/* Convert 2 MHz CNTPCT elapsed ticks (<= 200,000 = 100 ms) to 119.88 Hz (120000/1001) VD ticks
 * via single umull (2^32 / 16683.333... = 257441). Independent of H_MONI 60/90/120 Hz rate. */
static NI uint32_t vd_dt(uint32_t dt) {
    return (uint32_t)(((uint64_t)(dt + 8342u) * 257441ull) >> 32);
}
/* Type 1: split 9-bit 119.88 Hz liveview counter (wraps through 0x0000).
 * Type 2: linear 119.88 Hz S2 burst / PreCap counter (O+84 == X+20, non-zero once started).
 * mode = type | (H8 ? 4 : 0) fits in 4 ARM EABI regs:
 * H9 allows [-1,+4] on type 1 and [-2,+4] on type 2; H8 allows [-3,+4] on both. */
static NI int tag_ok(uint32_t mode,uint32_t a,uint32_t b,uint32_t dt) {
    uint32_t t=mode&3u, d, mask, ahead=(mode&4u)?2u:(t-1u);
    if (t==2u && (!a || !b)) return 0;
    if (a==b) return 1;
    if ((a|b)&(t==1u?0xffff00feu:0xffff0000u)) return 0;
    if (t==1u) {
        d=(b>>7)+(uint8_t)b-(a>>7)-(uint8_t)a;
        mask=511u;
    } else {
        d=b-a;
        mask=0xffffffffu;
    }
    return ((dt-d+1u+ahead)&mask)<=5u+ahead;
}
#pragma clang attribute pop
static NI uint64_t rt_eval_proposal(uint32_t local, uint32_t yc) {
    P1S3Header *h=HDR;
    volatile P1S3RtState *rt=&h->rt;
    P1S3Proposal p __attribute__((aligned(8)));
    const P1S3RtExt *e=&p.rt;
    uint32_t g=rt->cp_generation, why=D_INACTIVE;
    if (!g || !rt_active()) goto fail; /* only H1/H7 own cp_generation */
    why=D_TORN;
    uint32_t commit=read_stable_proposal(&p);
    if (h->magic!=P1S3_MAGIC || !commit) goto fail;
    why=D_PERMIT;
    if (e->permit!=1) { h->no_permit[yc]++;goto fail; }
    if (e->cp_generation!=g) { h->wrong_generation[yc]++;goto fail; }
    if (!e->press || !e->subject ||
        e->seal!=P1S3_RT_SEAL || (p.flags&(P1S3_PF_RT|P1S3_PF_AF_EN))!=(P1S3_PF_RT|P1S3_PF_AF_EN) ||
        p.class_id-1u>6u || p.af_kind-1u>2u || p.af_score-350u>650u ||
        ((uint32_t)p.ref_l0_w|((uint32_t)p.ref_l0_h<<16))!=RT_DIMS_STILL) goto fail;
    why=D_AGE;
    uint64_t now=read_cntpct();
    if (p.moni_seq<g || !check_proposal_fresh(h,&p,now)) goto fail;
    uint32_t x=p.af_x0,y=p.af_y0,r=p.af_x1,b=p.af_y1;
    why=D_BOX;
    if (r<=x || b<=y || r>=640 || b>=426 || (x+r)/2!=p.af_cx || (y+b)/2!=p.af_cy) goto fail;
    uint32_t base=local+(yc?8:0);
    why=D_SOURCE;
    if (rd32(local+(yc?84:68))) goto fail;
    why=D_FLAGS;
    if (rd32(base+16)!=RT_DIMS_STILL || rd8(base+21)!=1 || rd8(base+22)!=1 ||
        !rd32(local+(yc?72:56)) || (yc? rd8(local+90)!=1 : (rd8(local+65)!=1 || rd8(local+72)))) goto fail;
    uint32_t type=yc?rd8(local):rd32(local+80);
    uint32_t id=yc?(type==1?rd16(local+4):rd32(local+20)):rd32(local+84);
    why=D_ID;
    uint32_t age=h->moni_total-p.moni_seq;
    uint32_t vdt=vd_dt((uint32_t)(now-p.capture_tick));
    uint32_t ticket=rt->af_ticket;
    uint32_t key=type|(p.class_id<<8)|((p.flags&P1S3_PF_OVERRIDE_STOCK)<<6);
    if (type-1u>1u || !tag_ok(type|(yc?0u:4u),p.native_id,id,vdt)) {
        h->reject_tag=p.native_id; h->reject_local=id; h->reject_age=age | (type<<16) | ((yc^1u)<<31);
        goto fail;
    }
    uint64_t box=(uint64_t)x | ((uint64_t)y<<16) | ((uint64_t)(r-x)<<32) | ((uint64_t)(b-y)<<48);
    if (yc) {
        dmb_sy();
        why=D_TICKET;
        uint32_t tlim=(p.flags&P1S3_PF_STEADY)?12u:P1S3_MAX_FRAME_AGE;
        if (!ticket || h->ticket_gen!=g || h->ticket_type!=key ||
            h->ticket_subject!=e->subject || h->ticket_press!=e->press ||
            h->moni_total-h->ticket_frame>4u) goto fail;
        /* Both consumers independently bound to a common sample. Never
         * accumulate phase errors by using one consumer as the other's clock. */
        if (ticket!=p.seq_guard && (ticket+2u!=p.seq_guard || h->moni_total-h->ticket_seq>tlim ||
            now-h->ticket_tick>P1S3_MAX_TICK_AGE ||
            !tag_ok(type,h->ticket_origin,id,vd_dt((uint32_t)(now-h->ticket_tick))))) goto fail;
        box=h->ticket_box;
    }
    if (!(p.flags&P1S3_PF_OVERRIDE_STOCK) && rt_stock_eye_busy()) {
        rt->rt_yield_stock++;
        why=D_EYE;
        goto fail;
    }
    dmb_sy();
    why=D_RACE;
    if (!rt_active() || rt->cp_generation!=g || rd32(P1S3_PUB_VA)!=commit ||
        (yc && rt->af_ticket!=ticket)) goto fail;
    if (!yc) {
        rt->af_ticket=0;
        dmb_sy();
        h->ticket_gen=g; h->ticket_type=key;
        h->ticket_seq=p.moni_seq; h->ticket_tick=p.capture_tick;
        h->ticket_origin=p.native_id; h->ticket_box=box; h->ticket_subject=e->subject;
        h->ticket_press=e->press; h->ticket_frame=h->moni_total;
        rt->af_local_id=id;
        dmb_sy();
        rt->af_ticket=p.seq_guard;
        rt->rt_af_applied++;
    } else rt->rt_yc_applied++;
    h->applied_guard[yc]=yc?ticket:p.seq_guard;
    mark(yc,D_OK);
    /* H8 and H9 now use the same confirmed geometry. */
    return box;
fail:
    if ((!yc && why!=D_TORN) || why==D_PERMIT || why==D_EYE || why==D_SOURCE) rt->af_ticket=0;
    rt->rt_rejects++;
    mark(yc,why);
    return 0;
}

#pragma clang attribute push (__attribute__((minsize)), apply_to = function)
void p1s3_on_rt_af(uint32_t o,uint32_t i) {
    mark(0,D_ENTER);
    if (((i|o)&3u) || i-CP_VA_MIN>CP_VA_MAX-CP_VA_MIN-120u || o-CP_VA_MIN>CP_VA_MAX-CP_VA_MIN-92u) {mark(0,D_POINTER);return;}
    if (rd16(i) || rd8(i+5) || rd8(i+119)!=1 || rd32(i+44)!=2) {
        mark(0,D_CONTEXT); return;
    }
    uint64_t z = rt_eval_proposal(o, 0u);
    if (z) {
        for (uint32_t j = 24u; j <= 40u; j += 8u) {
            wr32(o + j, (uint32_t)z);
            wr32(o + j + 4u, (uint32_t)(z >> 32));
        }
    }
}

extern void original_yc(uint32_t *receiver);

/* H9 (0x00302BAC): Yc tracking box override using a stack-local copy of X (zero mutation of stock X!) */
__attribute__((section(".stub_yc"), used))
void stub_yc(uint32_t *r) {
    mark(1,D_ENTER);
    if (r[4]-CP_VA_MIN>CP_VA_MAX-CP_VA_MIN-470u || r[1]-CP_VA_MIN>CP_VA_MAX-CP_VA_MIN-3u) mark(1,D_POINTER);
    else if (rd8(r[4]+0x1D5u) || rd8(r[1]+2u)!=1u) mark(1,D_CONTEXT);
    /* Exactly four X slots. For d=i*(2048-16), i=0..3, (d+48)>>11=i.
     * Multiplication after masking enforces exact equality even on wrap. */
    else if (r[3]-RT_X_RING_VA != (((r[3]-RT_X_RING_VA+48u)>>11)&3u)*2032u) mark(1,D_POINTER);
    else {
        uint32_t tmp[32];
        copy_bytes(tmp,r,24u);
        tmp[3]=(uint32_t)(uintptr_t)(tmp+6);
        copy_bytes(tmp+6,(const void *)(uintptr_t)r[3],104u);
        uint64_t z=rt_eval_proposal(tmp[3],1u);
        if (z) {
            for (uint32_t j = 14u; j <= 20u; j += 2u) {
                tmp[j] = (uint32_t)z;
                tmp[j + 1u] = (uint32_t)(z >> 32);
            }
            original_yc(tmp);
            return;
        }
    }
    original_yc(r);
}
#pragma clang attribute pop
