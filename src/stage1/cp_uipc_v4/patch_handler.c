/* SPDX-License-Identifier: GPL-3.0-or-later
 * UIPC v4 runtime CP patching protocol originates from Pilot (https://github.com/Himpq/Pilot, GPL-3.0).
 * Adapted for Sony ILCE-1 (gen-1) official firmware 4.00.
 */
#include <stdint.h>

/* ILCE-1 (gen-1) 4.00 Minimal CP UIPC v4 Patch Handler
 * Placed at rodata_gap CP VA 0x00f41b64..0x00f41eff (924 B code budget).
 * Status receipt slot: 0x00f41f00..0x00f41f0f (16 B).
 * Self-protection range: 0x00f41b64..0x00f41f40 (cannot overwrite self or status).
 * RX smoke scratch slot: 0x00f41f40..0x00f41fff (192 B, writable via UIPC v4).
 *
 * Allowed target ranges (all verified live on ILCE-1 4.00 via cp_ro_survey v6):
 *   1) BOOT_GAP: 0x0010a000..0x00128000 (120 KiB RW nz=0 cave; can be flipped RX via L2_MB1)
 *   2) EXEC_MAP: 0x00128000..0x00f42000 (.text + .rodata, excluding SELF_START..SELF_END)
 *   3) DATA_MAP: 0x00f42000..0x010c0000 (.data; strictly excludes unmapped guard 0x010c0000)
 *   4) BSS_MAP : 0x010c1000..0x015da000 (.bss; starts strictly after guard 0x010c0000)
 *   5) L2_MB1  : 0x015e0000..0x015e0400 (live L2 table for 0x00100000..0x001fffff)
 */

#define PATCH_COMMAND 0x7Eu
#define PATCH_VER_V3  3u
#define PATCH_VER_V4  4u
#define PATCH_V3_LEN  20u
#define PATCH_V4_HDR  8u
#define PATCH_V4_ENT  6u
#define PATCH_MAX_LEN 4096u

#define BOOT_GAP_START 0x0010A000u
#define BOOT_GAP_END   0x00128000u
#define EXEC_START     0x00128000u
#define EXEC_END       0x00F42000u
#define SELF_START     0x00F41B64u
#define SELF_END       0x00F41F40u
#define DATA_START     0x00F42000u
#define DATA_END       0x010C0000u /* guard page at 0x010C0000..0x010C0FFF excluded */
#define BSS_START      0x010C1000u
#define BSS_END        0x015DA000u
#define L2_MB1_START   0x015E0000u
#define L2_MB1_END     0x015E0400u

#define STATUS_VA      0x00F41F00u
#define STATUS_MAGIC   0x50544348u /* 'PTCH' */

enum {
    PATCH_OK = 0,
    PATCH_BAD_LENGTH = 1,
    PATCH_BAD_HEADER = 2,
    PATCH_BAD_TARGET = 3,
    PATCH_OLD_VALUE_MISMATCH = 4,
    PATCH_READBACK_MISMATCH = 5,
    PATCH_BAD_SEQUENCE = 6,
    PATCH_BAD_WIDTH = 7,
};

__attribute__((noinline))
static uint32_t classify_range(uint32_t addr, uint32_t size) {
    if (size == 0u)
        return PATCH_BAD_WIDTH;
    uint32_t end = addr + size;
    if (end < addr)
        return PATCH_BAD_TARGET;
    /* 1) EXEC_MAP (.text + .rodata) excluding self+status */
    if (addr >= EXEC_START && end <= EXEC_END) {
        if (end <= SELF_START || addr >= SELF_END)
            return PATCH_OK;
        return PATCH_BAD_TARGET;
    }
    /* 2) DATA_MAP (.data before 0x010C0000 guard page) */
    if (addr >= DATA_START && end <= DATA_END)
        return PATCH_OK;
    /* 3) BSS_MAP (.bss after 0x010C0000 guard page) */
    if (addr >= BSS_START && end <= BSS_END)
        return PATCH_OK;
    /* 4) BOOT_GAP (120 KiB verified nz=0 RAM cave) */
    if (addr >= BOOT_GAP_START && end <= BOOT_GAP_END)
        return PATCH_OK;
    /* 5) L2_MB1 (live L2 PTE table for 0x00100000..0x001FFFFF) */
    if (addr >= L2_MB1_START && end <= L2_MB1_END)
        return PATCH_OK;
    return PATCH_BAD_TARGET;
}

static int mem_eq(const volatile uint8_t *a, const uint8_t *b, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) {
        if (a[i] != b[i])
            return 0;
    }
    return 1;
}

static inline uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline uint32_t read_u16(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}
static inline void write_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}
static inline void write_u16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

/* do_apply: 0 = validate entries (returns 0=ok, >0=error)
 *           1 = apply + DCCMVAC + ICIALLUIS + BPIALLIS + TLBIALLIS atomically
 *               under DACR=0xFFFFFFFF + IRQ disable; NEVER returns early before
 *               restoring DACR & CPSR! */
__attribute__((noinline))
static uint32_t run_entries(const uint8_t *p, uint32_t len, int do_apply) {
    uint32_t cpsr = 0u, dacr = 0u;
    if (do_apply) {
        uint32_t mgr = 0xFFFFFFFFu;
        __asm__ volatile(
            "mrs %0, cpsr\n\t"
            "cpsid i\n\t"
            "mrc p15, 0, %1, c3, c0, 0\n\t"
            "mcr p15, 0, %2, c3, c0, 0\n\t"
            "isb\n\t"
            : "=&r"(cpsr), "=&r"(dacr)
            : "r"(mgr)
            : "memory");
    }
    const uint8_t *end = p + len;
    uint32_t res = PATCH_OK;
    do {
        if ((uint32_t)(end - p) < PATCH_V4_ENT) {
            res = PATCH_BAD_LENGTH;
            break;
        }
        uint32_t dst = read_u32(p);
        uint32_t sz = read_u16(p + 4u);
        p += PATCH_V4_ENT;
        if (!do_apply) {
            uint32_t k = classify_range(dst, sz);
            if (k != PATCH_OK) {
                res = k;
                break;
            }
            if (sz > (uint32_t)(end - p)) {
                res = PATCH_BAD_LENGTH;
                break;
            }
            p += sz;
        } else {
            if (sz > (uint32_t)(end - p)) {
                res = PATCH_BAD_LENGTH;
                break;
            }
            volatile uint8_t *d = (volatile uint8_t *)dst;
            uint32_t n = sz;
            while (n--) {
                uint8_t v = *p++;
                *d = v;
                if (*d++ != v)
                    res = PATCH_READBACK_MISMATCH;
            }
            uint32_t ca = dst & ~31u;
            uint32_t ce = dst + sz;
            do {
                __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(ca) : "memory"); /* DCCMVAC */
                ca += 32u;
            } while (ca < ce);
        }
    } while (p < end);

    if (do_apply) {
        uint32_t zero = 0u;
        __asm__ volatile(
            "dsb\n\t"
            "mcr p15, 0, %0, c7, c1, 0\n\t"  /* ICIALLUIS */
            "mcr p15, 0, %0, c7, c1, 6\n\t"  /* BPIALLIS */
            "mcr p15, 0, %0, c8, c3, 0\n\t"  /* TLBIALLIS */
            "dsb\n\t"
            "isb\n\t"
            "mcr p15, 0, %1, c3, c0, 0\n\t"  /* restore DACR */
            "isb\n\t"
            "msr cpsr_c, %2\n\t"             /* restore IRQ mask */
            :
            : "r"(zero), "r"(dacr), "r"(cpsr)
            : "memory");
    }
    return res;
}

int cp_patch_apply(uint8_t *msg, uint32_t length) {
    uint32_t target = 0u;
    uint32_t seq = 0u;
    uint32_t result = PATCH_BAD_HEADER;
    const uint8_t *ent_buf = 0;
    uint32_t ent_len = 0u;

    /* Guard against osal_msg_size error (0xFFFFFC00) or oversized/short packets */
    if (!msg || length < PATCH_V4_HDR || length > PATCH_MAX_LEN) {
        result = PATCH_BAD_LENGTH;
        goto record_and_wipe;
    }

    uint8_t ver = msg[1];
    if (ver == PATCH_VER_V4) {
        seq = read_u32(msg + 4u);
        if (read_u16(msg + 2u) != 0u)
            goto record_and_wipe;
        ent_buf = msg + PATCH_V4_HDR;
        ent_len = length - PATCH_V4_HDR;
        result = run_entries(ent_buf, ent_len, 0);
        if (result != PATCH_OK)
            goto record_and_wipe;
    } else if (ver == PATCH_VER_V3) {
        if (length != PATCH_V3_LEN) {
            result = PATCH_BAD_LENGTH;
            goto record_and_wipe;
        }
        target = read_u32(msg + 4u);
        seq = read_u32(msg + 16u);
        uint32_t sz = msg[2];
        if (sz != 1u && sz != 2u && sz != 4u) {
            result = PATCH_BAD_WIDTH;
            goto record_and_wipe;
        }
        result = (sz > 1u && (target & 1u) != 0u) ? PATCH_BAD_TARGET
                                                  : classify_range(target, sz);
        if (result != PATCH_OK)
            goto record_and_wipe;
        if (!mem_eq((const volatile uint8_t *)target, msg + 8u, sz)) {
            result = PATCH_OLD_VALUE_MISMATCH;
            goto record_and_wipe;
        }
        /* Re-pack single entry in-place as v4 entry [dst(4), sz(2), data(sz)] */
        write_u32(msg + 6u, target);
        write_u16(msg + 10u, (uint16_t)sz);
        ent_buf = msg + 6u;
        ent_len = PATCH_V4_ENT + sz;
    } else {
        goto record_and_wipe;
    }

    if (seq == 0u) {
        result = PATCH_BAD_SEQUENCE;
        goto record_and_wipe;
    }

    result = run_entries(ent_buf, ent_len, 1);

record_and_wipe:
    {
        uint8_t st[PATCH_V4_ENT + 16u];
        write_u32(st + 0u, STATUS_VA);
        write_u16(st + 4u, 16u);
        write_u32(st + 6u, STATUS_MAGIC);
        write_u32(st + 10u, seq);
        write_u32(st + 14u, result);
        write_u32(st + 18u, target);
        (void)run_entries(st, PATCH_V4_ENT + 16u, 1);
    }
    if (msg && length <= PATCH_MAX_LEN) {
        uint32_t wl = (length > PATCH_V3_LEN) ? PATCH_V3_LEN : length;
        while (wl--)
            ((volatile uint8_t *)msg)[wl] = 0u;
    }
    return (int)result;
}
