/* Sony ILCE-1 (gen-1) stock 4.00 native "Histogram + Digital Level" coexistence.
 *
 * The stock LCD widget-visibility predicate (RVA 0x01dbfdec) ANDs four gates:
 *   gate1 0x01dbdfa0 -> gate2 0x01dbe02c -> gate2b 0x01dbe098 -> gate3 0x01dbf678.
 * For widget 5 = No242_Digitallevel only gate2 blocks the histogram page:
 *   gate2 indexes a 336 x 4 byte table in .rodata (RVA 0x039bab78) through the
 *   GOT pointer at RVA 0x0504b678 (single load site: 0x01dbe04c). Row 5 is
 *   {0,0,1,0}; page type 2 (histogram) reads column 3 via page map
 *   RVA 0x039b8b48 = {0,3,9,6} (byte 9 -> col-3 thunk at 0x01dbe084).
 * Copying the 1344-byte table into plugin .bss, setting row 5 column 3 to 1 and
 * pointing the GOT slot at the copy makes the stock renderer draw the stock level
 * gauge on the stock histogram page. No .text writes, no per-frame AP work, and
 * the swap is a single data-pointer store that can be pointed back at any time.
 *
 * A second visibility family (RVA 0x01dadaa0 -> table 0x039b4e48 via GOT slot
 * 0x0507a740, 515 x 4 rows, page map 0x039b1b60 = {0,15,10,5,20,15}) drives the
 * live-view LCD widget list; its level-page-only row is row 6. The same
 * one-column swap (row 6 col 3) enables the gauge there, and this is the family
 * the live-view LCD actually uses. Both families are patched and reverted
 * together.
 *
 * Layout: the gauge's visual centre sits 26 px below its rect centre in
 * landscape and, because the portrait rect is the exact 90-degree rotation of
 * the landscape rect, 26 px right of the rect centre in portrait. The B-land
 * (0x038a9f48) and B-port (0x038a3678) item 6 (type 0x4D) rects are shifted by
 * 26 px to compensate: landscape y 67 -> 41, portrait x 67 -> 41.
 *
 * Atomic fail-closed: exact 4.00 gate instruction words, page maps, stock rows,
 * GOT slot values and both stock rects are verified before any write. Every
 * write is either undone on the spot (GOT pointer, first rect offset) or never
 * happens, so a failed install never leaves a partial patch behind. The failing
 * step is kept in g_hl_reason / g_hlb_reason and emitted once into the AP log
 * (REC_HL_STATE, 14) for fetch-log.
 *
 * The whole patch is gated by the native "Extension" menu row 14
 * (EXT_HL, default off). hl_set_enabled() returns whether the requested state
 * is really active, so the menu switch always mirrors the applied state. */
#ifndef A1_UNIFIED_V2_HIST_LEVEL_PATCH_H
#define A1_UNIFIED_V2_HIST_LEVEL_PATCH_H

enum {
    HL_RVA_GATE2       = 0x01dbe02cu,  /* gate2 visibility thunk */
    HL_RVA_GATE2_SLOT  = 0x0504b678u,  /* GOT slot -> HL_RVA_TABLE (RELRO) */
    HL_RVA_TABLE       = 0x039bab78u,  /* 336 widgets * 4 page columns */
    HL_RVA_PAGE_MAP    = 0x039b8b48u,  /* 4 page types -> table column */
    HL_WIDGETS         = 336u,
    HL_TABLE_BYTES     = HL_WIDGETS * 4u,
    HL_ROW_LEVEL       = 5u,           /* No242_Digitallevel */
    HL_ROW_HISTOGRAM   = 26u,          /* No236_Histogram (reference row) */
    HL_COL_HISTOGRAM   = 3u,           /* page type 2 -> column 3 */
    HL_PATCH_OFF       = HL_ROW_LEVEL * 4u + HL_COL_HISTOGRAM,
    /* g_hl_reason codes (reported through REC_HL_STATE) */
    HL_R_ELF           = 1u,           /* nr_parse_appfw_elf failed */
    HL_R_GATE_BOUNDS   = 2u,
    HL_R_TABLE_BOUNDS  = 3u,
    HL_R_GATE_FP       = 4u,           /* gate2 instruction fingerprint mismatch */
    HL_R_PAGEMAP       = 5u,
    HL_R_ROW5          = 6u,
    HL_R_ROW26         = 7u,
    HL_R_SLOT_VALUE    = 8u,           /* GOT slot does not hold table RVA yet */
    HL_R_PATCH_FAIL    = 9u,           /* mprotect / store / restore failed */
    /* ---- Family B: second (live-view LCD) visibility family, 515 items, 4-col table ---- */
    HLB_RVA_GATE2      = 0x01dadaa0u,  /* gate2 thunk of family B */
    HLB_RVA_SLOT       = 0x0507a740u,  /* GOT slot -> HLB_RVA_TABLE */
    HLB_RVA_TABLE      = 0x039b4e48u,  /* 515 items * 4 page columns */
    HLB_RVA_PAGEMAP    = 0x039b1b60u,  /* 6 page types -> column thunk */
    HLB_ROW_LEVEL      = 6u,           /* level-page-only widget in family B */
    HLB_WIDGETS        = 515u,         /* family B has 515 item rows (0x689c / 0x34) */
    HLB_TABLE_BYTES    = HLB_WIDGETS * 4u,
    HLB_R_ELF          = 1u,
    HLB_R_GATE_FP      = 2u,
    HLB_R_PAGEMAP      = 3u,
    HLB_R_TABLE_BOUNDS = 4u,
    HLB_R_ROW6         = 5u,
    HLB_R_SLOT_VALUE   = 6u,
    HLB_R_PATCH_FAIL   = 7u,
    HLB_R_RECT         = 8u,
};

static uint8_t g_hl_table[HL_TABLE_BYTES] __attribute__((aligned(16)));
static uint8_t g_hl_table_b[HLB_TABLE_BYTES] __attribute__((aligned(16)));
static volatile i32 g_hl_state;        /* 0 = idle, 1 = active, -1 = fail-closed */
static volatile i32 g_hl_reason;       /* HL_R_* of the last failed step (0 = ok) */
static volatile i32 g_hlb_state;
static volatile i32 g_hlb_reason;
static volatile i32 g_hl_want = 0;   /* menu toggle: 0 = off by default (user opt-in) */

static int hl_row_equals(const uint8_t *row, uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    return row[0] == a && row[1] == b && row[2] == c && row[3] == d;
}

/* Put a GOT slot back to the stock table if it currently points at the plugin
 * copy. Both are safe to call when nothing was changed. */
static void hl_revert_slot_a(const NrElfBounds *e, uintptr_t base) {
    uintptr_t slot = base + HL_RVA_GATE2_SLOT;
    if (*(const volatile uintptr_t *)slot == (uintptr_t)g_hl_table)
        (void)nr_patch_data_ptr(e, slot, (uintptr_t)g_hl_table, base + HL_RVA_TABLE);
}
static void hl_revert_slot_b(const NrElfBounds *e, uintptr_t base) {
    uintptr_t slot = base + HLB_RVA_SLOT;
    if (*(const volatile uintptr_t *)slot == (uintptr_t)g_hl_table_b)
        (void)nr_patch_data_ptr(e, slot, (uintptr_t)g_hl_table_b, base + HLB_RVA_TABLE);
}

/* The install/rollback/toggle state changes are rare; only log a (state, reason)
 * pair when it differs from the previous one so retries cannot flood the log. */
static void hl_log_state(u32 code, u32 reason) {
    static i32 last = -1;
    i32 now = (i32)(((code & 0xFFu) << 24) | (reason & 0xFFFFFFu));
    if (now == last) return;
    last = now;
    uprecap_log_hl(code, reason);
}

static int hl_install(uintptr_t base) {
    NrElfBounds e;
    if (!nr_parse_appfw_elf(base, &e)) { g_hl_reason = (i32)HL_R_ELF; return -1; }

    uintptr_t gate = base + HL_RVA_GATE2;
    uintptr_t tbl  = base + HL_RVA_TABLE;
    if (gate < e.rx_lo || gate + 0x68u > e.rx_hi) { g_hl_reason = (i32)HL_R_GATE_BOUNDS; return -1; }
    if (tbl < e.rx_lo || tbl + HL_TABLE_BYTES > e.rx_hi) { g_hl_reason = (i32)HL_R_TABLE_BOUNDS; return -1; }

    /* gate2 4.00 instruction fingerprint (add/ldr/cmp/b.hi/.../ldr x0,[x0,#0x678]
     * /ldrb w2,[x2,w3,uxtw] and the col-3 thunk ldrb w0,[x1,#3]; ret). */
    if (nr_rd32((const uint8_t *)(gate + 0x00u)) != 0x9140c400u ||
        nr_rd32((const uint8_t *)(gate + 0x04u)) != 0xb94bd003u ||
        nr_rd32((const uint8_t *)(gate + 0x20u)) != 0xf9433c00u ||
        nr_rd32((const uint8_t *)(gate + 0x24u)) != 0x38634842u ||
        nr_rd32((const uint8_t *)(gate + 0x58u)) != 0x8b010801u ||
        nr_rd32((const uint8_t *)(gate + 0x5cu)) != 0x39400c20u ||
        nr_rd32((const uint8_t *)(gate + 0x60u)) != 0xd65f03c0u) { g_hl_reason = (i32)HL_R_GATE_FP; return -1; }

    const uint8_t *pm = (const uint8_t *)(base + HL_RVA_PAGE_MAP);
    if (pm[0] != 0u || pm[1] != 3u || pm[2] != 9u || pm[3] != 6u) { g_hl_reason = (i32)HL_R_PAGEMAP; return -1; }

    const uint8_t *src = (const uint8_t *)tbl;
    if (!hl_row_equals(src + HL_ROW_LEVEL * 4u,     0u, 0u, 1u, 0u)) { g_hl_reason = (i32)HL_R_ROW5; return -1; }
    if (!hl_row_equals(src + HL_ROW_HISTOGRAM * 4u, 0u, 0u, 0u, 1u)) { g_hl_reason = (i32)HL_R_ROW26; return -1; }

    /* Distinguish a stale/foreign GOT slot value from a failed mprotect. */
    if (*(const uintptr_t *)(base + HL_RVA_GATE2_SLOT) != tbl) { g_hl_reason = (i32)HL_R_SLOT_VALUE; return -1; }

    memcpy(g_hl_table, src, HL_TABLE_BYTES);
    g_hl_table[HL_PATCH_OFF] = 1u;     /* exactly row 5 col 3: level also on histogram page */

    if (!nr_patch_data_ptr(&e, base + HL_RVA_GATE2_SLOT, (uintptr_t)tbl,
                           (uintptr_t)g_hl_table)) {
        hl_revert_slot_a(&e, base);   /* the store may have landed even if mprotect restore failed */
        g_hl_reason = (i32)HL_R_PATCH_FAIL; return -1;
    }
    g_hl_reason = 0;
    return 0;
}

/* The digital-level gauge's VISUAL center sits 26 px off its rect center, and
 * that offset ROTATES with the orientation (verified: the port rect (67,147)
 * is the exact 90-degree rotation of the land rect (147,67)). In landscape the
 * visual center is 26 px BELOW the rect center (stock center 240 renders at
 * 266, the "偏下" the user saw), so the rect is shifted up 26 px: y 67 -> 41.
 * In portrait that same 26 px offset is rotated onto the horizontal axis, so
 * the visual center lands 26 px RIGHT of the rect center (stock center 240
 * renders at 266, the "偏右" the user saw), and the rect is shifted LEFT 26 px:
 * x 67 -> 41; the portrait y stays stock (147). Exact 4.00 layout numbers,
 * item6 type 0x4D, verified byte-for-byte before every write. */
static int hl_shift_u16_ro(uintptr_t addr, u16 expect, u16 val) {
    if (*(const volatile u16 *)addr != expect) return 0;
    uintptr_t page = addr & ~(uintptr_t)4095u;
    if (sc6(NR_SYS_MPROTECT, (i64)page, 4096, 1 | 2 | 4, 0, 0, 0) != 0) return 0;
    *(volatile u16 *)addr = val;
    i64 rc = sc6(NR_SYS_MPROTECT, (i64)page, 4096, 1 | 4, 0, 0, 0);
    return rc == 0 ? 1 : 0;
}

static u16 hl_get_u16(uintptr_t addr) { return *(const volatile u16 *)addr; }

/* Verify both stock level rects are still at their 4.00 values (read-only). */
static int hl_rect_precheck_b(uintptr_t base) {
    uintptr_t tl = base + 0x038a9f48u;   /* B-land 640x480 item6 */
    if (nr_rd32((const uint8_t *)tl + 6u * 0x34u) != 0x4du) return 0;
    if (hl_get_u16(tl + 6u * 0x34u + 0x28u) != 147u || hl_get_u16(tl + 6u * 0x34u + 0x2au) != 67u ||
        hl_get_u16(tl + 6u * 0x34u + 0x2cu) != 346u || hl_get_u16(tl + 6u * 0x34u + 0x2eu) != 346u) return 0;
    uintptr_t tp = base + 0x038a3678u;   /* B-port 480x640 item6 */
    if (nr_rd32((const uint8_t *)tp + 6u * 0x34u) != 0x4du) return 0;
    if (hl_get_u16(tp + 6u * 0x34u + 0x28u) != 67u || hl_get_u16(tp + 6u * 0x34u + 0x2au) != 147u ||
        hl_get_u16(tp + 6u * 0x34u + 0x2cu) != 346u || hl_get_u16(tp + 6u * 0x34u + 0x2eu) != 346u) return 0;
    return 1;
}

/* Undo both 26 px offsets; each write only fires when the field still holds the
 * patched value 41, so calling this on a stock table (or twice) is harmless. */
static void hl_rect_unfix_b(uintptr_t base) {
    (void)hl_shift_u16_ro(base + 0x038a9f48u + 6u * 0x34u + 0x2au, 41u, 67u);  /* land y back */
    (void)hl_shift_u16_ro(base + 0x038a3678u + 6u * 0x34u + 0x28u, 41u, 67u);  /* port x back */
}

/* Apply both offsets; if the second write fails, undo the first one. */
static int hl_fix_rect_b(uintptr_t base) {
    if (!hl_rect_precheck_b(base)) return 0;
    if (!hl_shift_u16_ro(base + 0x038a9f48u + 6u * 0x34u + 0x2au, 67u, 41u)) return 0;   /* land y up 26 */
    if (!hl_shift_u16_ro(base + 0x038a3678u + 6u * 0x34u + 0x28u, 67u, 41u)) {           /* port x left 26 */
        hl_rect_unfix_b(base);
        return 0;
    }
    return 1;
}

/* Family B (same single-byte idea, separate GOT slot/table):
 * gate 0x1dadaa0 indexes 336x4 table 0x039b4e48 via GOT slot 0x0507a740, page map
 * 0x039b1b60 = {0,15,10,5,20,15}; its level-page-only widget is row 6 (No419-like). */
static int hl_install_b(uintptr_t base, const NrElfBounds *e) {
    uintptr_t gate = base + HLB_RVA_GATE2;
    uintptr_t tbl  = base + HLB_RVA_TABLE;
    uintptr_t slot = base + HLB_RVA_SLOT;
    if (gate < e->rx_lo || gate + 0x20u > e->rx_hi) { g_hlb_reason = (i32)HLB_R_GATE_FP; return -1; }
    if (nr_rd32((const uint8_t *)gate) != 0x9140cc00u ||
        nr_rd32((const uint8_t *)(gate + 0x04u)) != 0xb9405802u ||
        nr_rd32((const uint8_t *)(gate + 0x08u)) != 0x7100145fu ||
        nr_rd32((const uint8_t *)(gate + 0x0cu)) != 0x54000368u) { g_hlb_reason = (i32)HLB_R_GATE_FP; return -1; }
    if (tbl < e->rx_lo || tbl + HLB_TABLE_BYTES > e->rx_hi) { g_hlb_reason = (i32)HLB_R_TABLE_BOUNDS; return -1; }
    const uint8_t *pm = (const uint8_t *)(base + HLB_RVA_PAGEMAP);
    if (pm[0] != 0u || pm[1] != 15u || pm[2] != 10u || pm[3] != 5u ||
        pm[4] != 20u || pm[5] != 15u) { g_hlb_reason = (i32)HLB_R_PAGEMAP; return -1; }
    const uint8_t *src = (const uint8_t *)tbl;
    if (!hl_row_equals(src + HLB_ROW_LEVEL * 4u, 0u, 0u, 1u, 0u)) { g_hlb_reason = (i32)HLB_R_ROW6; return -1; }
    if (*(const uintptr_t *)slot != tbl) { g_hlb_reason = (i32)HLB_R_SLOT_VALUE; return -1; }
    if (!hl_rect_precheck_b(base)) { g_hlb_reason = (i32)HLB_R_RECT; return -1; }
    memcpy(g_hl_table_b, src, HLB_TABLE_BYTES);
    g_hl_table_b[HLB_ROW_LEVEL * 4u + 3u] = 1u; /* row6: {0,0,1,0} -> also histogram page (col 3) */
    if (!nr_patch_data_ptr(e, slot, (uintptr_t)tbl, (uintptr_t)g_hl_table_b)) {
        hl_revert_slot_b(e, base);    /* the store may have landed even if mprotect restore failed */
        g_hlb_reason = (i32)HLB_R_PATCH_FAIL; return -1;
    }
    if (!hl_fix_rect_b(base)) {
        hl_rect_unfix_b(base);        /* also catches a rect write whose mprotect restore failed */
        hl_revert_slot_b(e, base);
        g_hlb_reason = (i32)HLB_R_RECT; return -1;
    }
    g_hlb_reason = 0;
    return 0;
}

/* Owner-thread one-shot: retries until appfw_base is known, then latches. */
static void hl_owner_tick(uintptr_t appfw_base) {
    if (!appfw_base) return;
    if (!__atomic_load_n(&g_hl_want, __ATOMIC_ACQUIRE)) return;
    if (__atomic_load_n(&g_hl_state, __ATOMIC_ACQUIRE) == 0) {
        int rc = hl_install(appfw_base);
        __atomic_store_n(&g_hl_state, rc == 0 ? 1 : -1, __ATOMIC_RELEASE);
        hl_log_state(rc == 0 ? 1u : 0xFFFFFFFFu, (u32)g_hl_reason);
    }
    if (__atomic_load_n(&g_hlb_state, __ATOMIC_ACQUIRE) == 0) {
        NrElfBounds e;
        int rcb;
        if (nr_parse_appfw_elf(appfw_base, &e)) rcb = hl_install_b(appfw_base, &e);
        else { g_hlb_reason = (i32)HLB_R_ELF; rcb = -1; }
        __atomic_store_n(&g_hlb_state, rcb == 0 ? 1 : -1, __ATOMIC_RELEASE);
        hl_log_state(rcb == 0 ? 2u : 0xFFFFFFFEu, (u32)g_hlb_reason);
    }
}

/* Undo everything that may have been applied, whatever g_hl_state / g_hlb_state
 * say: a failed install can leave a half-applied patch (GOT slot switched, only
 * the landscape offset written). Each restore is conditional on the current
 * value, so this is idempotent and never disturbs stock data. */
static void hl_revert_all(void) {
    uintptr_t base = (uintptr_t)g_hud_appfw_base;
    if (base) {
        NrElfBounds e;
        if (nr_parse_appfw_elf(base, &e)) {
            hl_revert_slot_b(&e, base);
            hl_rect_unfix_b(base);
            hl_revert_slot_a(&e, base);
        }
    }
    __atomic_store_n(&g_hl_state, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&g_hlb_state, 0, __ATOMIC_RELEASE);
}

/* Returns 1 when the requested state is really active, 0 when the install
 * failed closed. On failure nothing is left behind and the menu switch stays
 * Off (settings_impl only stores a1_hl_on = v on success). */
int hl_set_enabled(u32 on) {
    if (!on) {
        __atomic_store_n(&g_hl_want, 0, __ATOMIC_RELEASE);
        hl_revert_all();
        return 1;
    }
    uintptr_t base = (uintptr_t)g_hud_appfw_base;
    if (!base) return 0;   /* nothing applied yet; a later tick / toggle retries */
    /* A previous failure is latched as -1; clear it so an explicit on retries. */
    if (__atomic_load_n(&g_hl_state, __ATOMIC_ACQUIRE) != 1)
        __atomic_store_n(&g_hl_state, 0, __ATOMIC_RELEASE);
    if (__atomic_load_n(&g_hlb_state, __ATOMIC_ACQUIRE) != 1)
        __atomic_store_n(&g_hlb_state, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&g_hl_want, 1, __ATOMIC_RELEASE);
    hl_owner_tick(base);
    if (__atomic_load_n(&g_hl_state, __ATOMIC_ACQUIRE) == 1 &&
        __atomic_load_n(&g_hlb_state, __ATOMIC_ACQUIRE) == 1) return 1;
    /* Failed: leave nothing behind and keep the menu switch at Off. */
    __atomic_store_n(&g_hl_want, 0, __ATOMIC_RELEASE);
    hl_revert_all();
    return 0;
}

#endif /* A1_UNIFIED_V2_HIST_LEVEL_PATCH_H */
