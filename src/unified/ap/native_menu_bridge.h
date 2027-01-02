/* Sony ILCE-1 (gen-1) official 4.00 native Setup -> Extension Settings bridge.
 * Freestanding pure-RAM GOT pointer redirection (zero libc, zero .text writes,
 * zero RWX, zero .uxc edits), proven end-to-end on 100% stock unmodified A1 4.00
 * QEMU firmware (Trials 4/5: all 6 rows / 24 options + MENU close; Trial 7: same
 * persistent /setting/Backup.bin cold-boot recovery without plugin -> 59/59 OK).
 *
 * Fail-closed: if any appFw.so / libObj.so ELF header, dictionary count,
 * instruction fingerprint, stock menu tree header, or GOT slot value mismatches,
 * touches ZERO firmware memory and returns -1 so the C-key panel stays active. */
#ifndef A1_UNIFIED_V2_NATIVE_MENU_BRIDGE_H
#define A1_UNIFIED_V2_NATIVE_MENU_BRIDGE_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint32_t (*get_idx)(uint32_t row);
    int      (*row_enabled)(uint32_t row);
    int      (*opt_allowed)(uint32_t row, uint32_t idx);
    int      (*set_idx)(uint32_t row, uint32_t idx);
    int      (*use_zh)(void);
} A1NativeMenuOps;

enum {
#if ENABLE_PTP_TURBO
    NR_ROWS        = 14,
    NR_CHOICES     = 115,
#else
    NR_ROWS        = 13,
    NR_CHOICES     = 113,
#endif
    NR_FIRST_ITEM  = 1436,
    NR_FIRST_OPT   = 5204,
    NR_GROUP_ID    = 63,
    NR_TREE_BYTES  = 0x10ac8u,
    NR_SETUP_OFF   = 8u + 7u * 0x2158u,
    NR_EXTRA_OFF   = NR_SETUP_OFF + 16u + 14u * 568u,

    /* Private pseudo-RIDs in 0x02xxxxxx string namespace (0 hits in stock appFw.so). */
    NR_RID_BASE    = 0x02FFFF10u,
    NR_RID_GROUP   = NR_RID_BASE,
    NR_RID_TITLE0  = NR_RID_BASE + 1u,
    NR_RID_OPT0    = NR_RID_TITLE0 + NR_ROWS,
    NR_RID_END     = NR_RID_OPT0 + NR_CHOICES,

    /* ILCE-1 4.00 appFw.so ELF RVAs (SHA-256 3363623b...). */
    NR_RVA_PLT_LO          = 0x01360fe0u,
    NR_RVA_PLT_HI          = 0x01364490u,
    NR_RVA_FIND_SETTING    = 0x018952fcu,
    NR_RVA_INS_SETTING     = 0x019429d8u,
    NR_RVA_INS_OPTION      = 0x01942c2cu,
    NR_RVA_INS_PARENT      = 0x0194357cu,
    NR_RVA_STOCK_TREE      = 0x047df618u,
    NR_RVA_GOT_TREE        = 0x05062d70u,
    NR_RVA_GOT_SETSTR_RID  = 0x0509ff38u,
    NR_RVA_DICT_OPT        = 0x06a41668u,
    NR_RVA_DICT_PARENT     = 0x06a41728u,
    NR_RVA_DICT_SETTING    = 0x06a41758u,
    NR_RVA_DICT_NONSET     = 0x06a41788u,

    /* ILCE-1 4.00 libObj.so ResourceManager singleton RVA & zh-CN font ID. */
    NR_LIBOBJ_RM_PTR_RVA   = 0x002d2168u,
    NR_FONT_JA_ID          = 0x02066001u,
    NR_FONT_ZH_CN_ID       = 0x02066003u,

    /* ILCE-1 4.00 appFw.so live PRM_setting_language getter & .bss uint32_t RVA
     * (verified via Setup -> Area/Date -> Language item id=761 get_fn @ 0x018cf4cc
     * -> bl 0x02444cd8; 0=English, ..., 24=zh-TW, 25=zh-CN, ..., 33=fr-CA). */
    NR_RVA_GET_LANG        = 0x02444cd8u,
    NR_RVA_SETTING_LANG    = 0x072540d0u,
    NR_LANG_JA             = 1u,
    NR_LANG_ZH_CN          = 25u,

    /* appFw.so ELF RVA 0x036bc368 maps language options to resource banks.
     * IDs in lang.uxb differ from PRM values. */
    NR_LANG_RESOURCE       = 0x3bu,
    NR_BANK_JA             = 1u,
    NR_BANK_ZH_CN          = 23u,

    /* Linux AArch64 constants (freestanding). */
    NR_SYS_MPROTECT        = 226,
    NR_PROT_READ           = 1,
    NR_PROT_WRITE          = 2,
    NR_PT_LOAD             = 1u,
    NR_PT_GNU_RELRO        = 0x6474e552u,
    NR_PF_X                = 1u,
    NR_PF_W                = 2u,
};

typedef struct {
    uint8_t  e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint64_t e_entry;
    uint64_t e_phoff;
    uint64_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} NrElf64Ehdr;

typedef struct {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} NrElf64Phdr;

typedef uint32_t (*nr_get_fn)(void);
typedef uint32_t (*nr_set_fn)(uint32_t);
typedef void     (*nr_insert_fn)(uintptr_t, void *, void *);
typedef uintptr_t(*nr_find_fn)(uintptr_t, uint32_t);
typedef void     (*nr_setstr_rid_fn)(void *, uint32_t);
typedef void     (*nr_setstr_cstr_fn)(void *, const char *);

typedef struct { uint32_t id, pad; void *row; } NrPair;
typedef struct { uint32_t option, owner; } NrParent;
typedef struct { uint32_t u[48]; } NrRow;
typedef struct { uint32_t u[44]; } NrOption;

#if ENABLE_PTP_TURBO
static const uint32_t g_nr_row_sizes[NR_ROWS] = { 6, 2, 9, 2, 2, 2, 3, 2, 16, 5, 2, 2, 60, 2 };
static const uint32_t g_nr_row_base[NR_ROWS + 1] = { 0, 6, 8, 17, 19, 21, 23, 26, 28, 44, 49, 51, 53, 113, 115 };
#else
static const uint32_t g_nr_row_sizes[NR_ROWS] = { 6, 2, 9, 2, 2, 2, 3, 2, 16, 5, 2, 2, 60 };
static const uint32_t g_nr_row_base[NR_ROWS + 1] = { 0, 6, 8, 17, 19, 21, 23, 26, 28, 44, 49, 51, 53, 113 };
#endif

static const char *const g_nr_str_zh[] = {
    "\xe6\x89\xa9\xe5\xb1\x95\xe8\xae\xbe\xe7\xbd\xae",
    "\xe9\xa2\x84\xe6\x8b\x8d\xe6\x97\xb6\xe9\x95\xbf",
    "\xe4\xb8\xbb\xe4\xbd\x93\xe8\xaf\x86\xe5\x88\xab",
    "\xe8\xaf\x86\xe5\x88\xab\xe5\xaf\xb9\xe8\xb1\xa1",
    "\xe8\xaf\x86\xe5\x88\xab\xe9\x80\x9f\xe5\xba\xa6",
    "\xe8\xbf\xbd\xe8\xb8\xaa\xe7\x9f\xab\xe6\xad\xa3",
    "\xe5\x85\xa8\xe6\x97\xb6 DMF",
    "预拍起始触发",
    "副厂连拍解锁",
    "B门时长(分)",
    "快门声音",
    "组内循环回放",
    "B门定时",
    "B门时长(秒)",
#if ENABLE_PTP_TURBO
    "USB高速跟焦",
#endif
    "\xe5\x85\xb3\xe9\x97\xad",
    "0.1\xe7\xa7\x92",
    "0.3\xe7\xa7\x92",
    "0.5\xe7\xa7\x92",
    "0.7\xe7\xa7\x92",
    "1.0\xe7\xa7\x92",
    "\xe5\x85\xb3",
    "\xe5\xbc\x80",
    "\xe8\x87\xaa\xe5\x8a\xa8",
    "\xe9\x9a\x8f\xe7\x9b\xb8\xe6\x9c\xba",
    "\xe9\xb8\x9f\xe7\xb1\xbb",
    "\xe4\xba\xba",
    "\xe5\x8a\xa8\xe7\x89\xa9",
    "\xe6\x98\x86\xe8\x99\xab",
    "\xe9\xa3\x9e\xe6\x9c\xba",
    "\xe6\xb1\xbd\xe8\xbd\xa6",
    "\xe7\x81\xab\xe8\xbd\xa6",
    "\xe6\xa0\x87\xe5\x87\x86",
    "\xe9\xab\x98\xe7\xb2\xbe\xe5\xba\xa6",
    "\xe5\x8e\x9f\xe5\x8e\x82\xe8\xb7\x9f\xe8\xb8\xaa",
    "\xe5\xae\x9e\xe9\xaa\x8c\xe8\xb7\x9f\xe8\xb8\xaa",
    "\xe5\x85\xb3",
    "\xe5\xbc\x80",
    "半按快门",
    "AF操作指定按钮",
    "均有效",
    "关",
    "开",
    "00 min",
    "01 min",
    "02 min",
    "03 min",
    "04 min",
    "05 min",
    "06 min",
    "07 min",
    "08 min",
    "09 min",
    "10 min",
    "11 min",
    "12 min",
    "13 min",
    "14 min",
    "15 min",
    "原厂",
    "A1CLICK.WAV",
    "A1CLICK2.WAV",
    "A1CLICK3.WAV",
    "A1CLICK4.WAV",
    "关",
    "开",
    "关",
    "开",
    "00 s",
    "01 s",
    "02 s",
    "03 s",
    "04 s",
    "05 s",
    "06 s",
    "07 s",
    "08 s",
    "09 s",
    "10 s",
    "11 s",
    "12 s",
    "13 s",
    "14 s",
    "15 s",
    "16 s",
    "17 s",
    "18 s",
    "19 s",
    "20 s",
    "21 s",
    "22 s",
    "23 s",
    "24 s",
    "25 s",
    "26 s",
    "27 s",
    "28 s",
    "29 s",
    "30 s",
    "31 s",
    "32 s",
    "33 s",
    "34 s",
    "35 s",
    "36 s",
    "37 s",
    "38 s",
    "39 s",
    "40 s",
    "41 s",
    "42 s",
    "43 s",
    "44 s",
    "45 s",
    "46 s",
    "47 s",
    "48 s",
    "49 s",
    "50 s",
    "51 s",
    "52 s",
    "53 s",
    "54 s",
    "55 s",
    "56 s",
    "57 s",
    "58 s",
    "59 s",
#if ENABLE_PTP_TURBO
    "关",
    "开",
#endif
};

static const char *const g_nr_str_en[] = {
    "Extension",
    "Pre-Capture",
    "Subject AI",
    "Subject",
    "AI Speed",
    "RT Assist",
    "Full-Time DMF",
    "Pre-Cap Trigger",
    "3rd-party Burst Unlock",
    "BULB Minutes",
    "Shutter Sound",
    "Loop in Group",
    "BULB Timer",
    "BULB Seconds",
#if ENABLE_PTP_TURBO
    "USB Turbo AF",
#endif
    "Off",
    "0.1s",
    "0.3s",
    "0.5s",
    "0.7s",
    "1.0s",
    "Off",
    "On",
    "Auto",
    "Camera",
    "Bird",
    "Human",
    "Animal",
    "Insect",
    "Plane",
    "Car",
    "Train",
    "Normal",
    "Hi-Res",
    "Native",
    "Experimental",
    "Off",
    "On",
    "Half-press",
    "AF-On Button",
    "Both",
    "Off",
    "On",
    "00 min",
    "01 min",
    "02 min",
    "03 min",
    "04 min",
    "05 min",
    "06 min",
    "07 min",
    "08 min",
    "09 min",
    "10 min",
    "11 min",
    "12 min",
    "13 min",
    "14 min",
    "15 min",
    "Original",
    "A1CLICK.WAV",
    "A1CLICK2.WAV",
    "A1CLICK3.WAV",
    "A1CLICK4.WAV",
    "Off",
    "On",
    "Off",
    "On",
    "00 s",
    "01 s",
    "02 s",
    "03 s",
    "04 s",
    "05 s",
    "06 s",
    "07 s",
    "08 s",
    "09 s",
    "10 s",
    "11 s",
    "12 s",
    "13 s",
    "14 s",
    "15 s",
    "16 s",
    "17 s",
    "18 s",
    "19 s",
    "20 s",
    "21 s",
    "22 s",
    "23 s",
    "24 s",
    "25 s",
    "26 s",
    "27 s",
    "28 s",
    "29 s",
    "30 s",
    "31 s",
    "32 s",
    "33 s",
    "34 s",
    "35 s",
    "36 s",
    "37 s",
    "38 s",
    "39 s",
    "40 s",
    "41 s",
    "42 s",
    "43 s",
    "44 s",
    "45 s",
    "46 s",
    "47 s",
    "48 s",
    "49 s",
    "50 s",
    "51 s",
    "52 s",
    "53 s",
    "54 s",
    "55 s",
    "56 s",
    "57 s",
    "58 s",
    "59 s",
#if ENABLE_PTP_TURBO
    "Off",
    "On",
#endif
};

/* UTF-8, in exactly the same private RID order as the other two tables. */
static const char *const g_nr_str_ja[] = {
    "拡張設定",
    "プリ撮影時間",
    "被写体認識",
    "認識対象",
    "認識速度",
    "追尾補正",
    "フルタイムDMF",
    "プリ撮影開始",
    "他社レンズ連写解除",
    "バルブ時間(分)",
    "シャッター音",
    "グループ内ループ",
    "バルブタイマー",
    "バルブ時間(秒)",
#if ENABLE_PTP_TURBO
    "USB高速AF",
#endif
    "切",
    "0.1秒",
    "0.3秒",
    "0.5秒",
    "0.7秒",
    "1.0秒",
    "切",
    "入",
    "オート",
    "カメラ設定",
    "鳥",
    "人物",
    "動物",
    "昆虫",
    "飛行機",
    "車",
    "列車",
    "標準",
    "高精度",
    "通常",
    "テスト版",
    "切",
    "入",
    "シャッター半押し",
    "AFオンボタン",
    "両方有効",
    "切",
    "入",
    "00 min",
    "01 min",
    "02 min",
    "03 min",
    "04 min",
    "05 min",
    "06 min",
    "07 min",
    "08 min",
    "09 min",
    "10 min",
    "11 min",
    "12 min",
    "13 min",
    "14 min",
    "15 min",
    "標準",
    "A1CLICK.WAV",
    "A1CLICK2.WAV",
    "A1CLICK3.WAV",
    "A1CLICK4.WAV",
    "切",
    "入",
    "切",
    "入",
    "00 s",
    "01 s",
    "02 s",
    "03 s",
    "04 s",
    "05 s",
    "06 s",
    "07 s",
    "08 s",
    "09 s",
    "10 s",
    "11 s",
    "12 s",
    "13 s",
    "14 s",
    "15 s",
    "16 s",
    "17 s",
    "18 s",
    "19 s",
    "20 s",
    "21 s",
    "22 s",
    "23 s",
    "24 s",
    "25 s",
    "26 s",
    "27 s",
    "28 s",
    "29 s",
    "30 s",
    "31 s",
    "32 s",
    "33 s",
    "34 s",
    "35 s",
    "36 s",
    "37 s",
    "38 s",
    "39 s",
    "40 s",
    "41 s",
    "42 s",
    "43 s",
    "44 s",
    "45 s",
    "46 s",
    "47 s",
    "48 s",
    "49 s",
    "50 s",
    "51 s",
    "52 s",
    "53 s",
    "54 s",
    "55 s",
    "56 s",
    "57 s",
    "58 s",
    "59 s",
#if ENABLE_PTP_TURBO
    "切",
    "入",
#endif
};
_Static_assert(sizeof(g_nr_str_zh) / sizeof(g_nr_str_zh[0]) == NR_RID_END-NR_RID_BASE,
               "Chinese table must cover every private RID");
_Static_assert(sizeof(g_nr_str_en) / sizeof(g_nr_str_en[0]) == NR_RID_END-NR_RID_BASE,
               "English table must cover every private RID");
_Static_assert(sizeof(g_nr_str_ja) / sizeof(g_nr_str_ja[0]) == NR_RID_END-NR_RID_BASE,
               "Japanese table must cover every private RID");

static uint8_t  g_nr_menu_tree[NR_TREE_BYTES] __attribute__((aligned(16)));
static NrRow    g_nr_rows[NR_ROWS] __attribute__((aligned(16)));
static NrOption g_nr_opts[NR_CHOICES] __attribute__((aligned(16)));
static NrPair   g_nr_item_pairs[NR_ROWS];
_Static_assert(NR_FIRST_OPT > 5203, "FL aliases");
static NrPair   g_nr_opt_pairs[NR_CHOICES];
static NrParent g_nr_parents[NR_CHOICES];

static A1NativeMenuOps   g_nr_ops;
static uintptr_t         g_nr_appfw_base;
static uintptr_t         g_nr_libobj_base;
static const volatile uint32_t *g_nr_lang_ptr;
static nr_setstr_rid_fn  g_nr_orig_setstr_rid;
static nr_setstr_cstr_fn g_nr_orig_setstr_cstr;
static uint32_t          g_nr_installed;
static uint32_t          g_nr_commits[NR_ROWS];
static uint32_t          g_nr_str_hits;

typedef struct {
    uintptr_t base;
    uintptr_t relro_lo;
    uintptr_t relro_hi;
    uintptr_t rw_lo;
    uintptr_t rw_hi;
    uintptr_t rx_lo;
    uintptr_t rx_hi;
} NrElfBounds;

static inline uint32_t nr_rd32(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static inline void nr_wr32(uint8_t *p, uint32_t v) {
    memcpy(p, &v, 4);
}

static inline void nr_wr64(uint32_t *u, uint32_t byte_off, uintptr_t v) {
    memcpy((uint8_t *)u + byte_off, &v, sizeof(v));
}

static int nr_parse_appfw_elf(uintptr_t base, NrElfBounds *out) {
    memset(out, 0, sizeof(*out));
    if (!base || (base & 4095u)) return 0;
    const NrElf64Ehdr *eh = (const NrElf64Ehdr *)base;
    if (eh->e_ident[0] != 0x7fu || eh->e_ident[1] != 'E' ||
        eh->e_ident[2] != 'L'  || eh->e_ident[3] != 'F' ||
        eh->e_ident[4] != 2u   || eh->e_machine != 183u ||
        eh->e_phentsize != sizeof(NrElf64Phdr) ||
        eh->e_phnum == 0u || eh->e_phnum > 64u ||
        eh->e_phoff < sizeof(NrElf64Ehdr) || eh->e_phoff > 4096u) {
        return 0;
    }
    out->base = base;
    const NrElf64Phdr *ph = (const NrElf64Phdr *)(base + (uintptr_t)eh->e_phoff);
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type == NR_PT_GNU_RELRO) {
            out->relro_lo = base + (uintptr_t)ph[i].p_vaddr;
            out->relro_hi = (out->relro_lo + (uintptr_t)ph[i].p_memsz + 4095u) & ~(uintptr_t)4095u;
        } else if (ph[i].p_type == NR_PT_LOAD) {
            uintptr_t lo = base + (uintptr_t)ph[i].p_vaddr;
            uintptr_t hi = lo + (uintptr_t)ph[i].p_memsz;
            if ((ph[i].p_flags & NR_PF_X) != 0u) {
                if (!out->rx_lo || lo < out->rx_lo) out->rx_lo = lo;
                if (hi > out->rx_hi) out->rx_hi = hi;
            } else if ((ph[i].p_flags & NR_PF_W) != 0u) {
                if (!out->rw_lo || lo < out->rw_lo) out->rw_lo = lo;
                if (hi > out->rw_hi) out->rw_hi = hi;
            }
        }
    }
    return (out->rw_lo && out->rw_hi > out->rw_lo && out->relro_lo && out->relro_hi > out->relro_lo) ? 1 : 0;
}

/* Check the 4.00 resource layout once at registration. A lookup failure
 * disables localized strings only. No call into the settings or font manager. */
static int nr_locale_layout(uintptr_t base) {
    NrElfBounds e;
    if (!nr_parse_appfw_elf(base, &e) ||
        base + 0x119d98u < e.rx_lo || base + 0x170c00u > e.rx_hi ||
        base + NR_LIBOBJ_RM_PTR_RVA < e.rw_lo ||
        base + NR_LIBOBJ_RM_PTR_RVA + sizeof(uintptr_t) > e.rw_hi) return 0;
    /* libObj.so ELF RVAs. switchBank loads the singleton and database,
     * then uses a 16-byte bank record with a byte selector at offset 8. */
    const uint8_t *b = (const uint8_t *)base;
    return nr_rd32(b + 0x170bf8u) == 0xd0000b00u &&
           nr_rd32(b + 0x170bfcu) == 0xf940b400u &&
           nr_rd32(b + 0x119d98u) == 0xf9401000u &&
           nr_rd32(b + 0x11f89cu) == 0x91042000u &&
           nr_rd32(b + 0x1236ccu) == 0x79400402u &&
           nr_rd32(b + 0x1236e4u) == 0xf9400814u &&
           nr_rd32(b + 0x1236e8u) == 0xd37c3c33u &&
           nr_rd32(b + 0x1236f4u) == 0x394022a2u &&
           nr_rd32(b + 0x123720u) == 0x390022b6u;
}

static void nr_bind_locale(const NrElfBounds *e, uintptr_t libobj_base) {
    uintptr_t b = e->base;
    g_nr_libobj_base = libobj_base;
    g_nr_lang_ptr = 0;
    if (b + NR_RVA_GET_LANG >= e->rx_lo && b + NR_RVA_GET_LANG + 20u <= e->rx_hi &&
        b + NR_RVA_SETTING_LANG >= e->rw_lo &&
        b + NR_RVA_SETTING_LANG + 4u <= e->rw_hi) {
        const uint32_t *gl = (const uint32_t *)(b + NR_RVA_GET_LANG);
        if (gl[0] == 0xd0026f60u && gl[1] == 0x91156000u && gl[2] == 0x91408400u &&
            gl[3] == 0x912de000u && gl[4] == 0xd65f03c0u &&
            nr_locale_layout(libobj_base)) {
            g_nr_lang_ptr = (const volatile uint32_t *)(b + NR_RVA_SETTING_LANG);
        }
    }
}

static int nr_active_font(uint32_t font, uint8_t bank) {
    const uint8_t *rm = *(const uint8_t *volatile *)(g_nr_libobj_base + NR_LIBOBJ_RM_PTR_RVA);
    if (!rm || ((uintptr_t)rm & 7u) || rm[0x41] != 1 ||
        *(const uint8_t *const *)(rm + 0x38) != rm + 0x90) return 0;
    uint32_t count = rm[0x40];
    if (!count || count > 32) return 0;
    uint32_t i = 0;
    while (i < count && nr_rd32(rm + 0x90 + 4u * i) != font) ++i;
    if (i == count) return 0;

    /* UI thread only. Never keep resource pointers across setString calls.
     * Read the active selector, not the transient resource handle at +0. */
    const uint8_t *db = *(const uint8_t *volatile *)(rm + 0x20);
    if (!db || ((uintptr_t)db & 7u) ||
        *(const uint16_t *)(db + 0x10a) <= NR_LANG_RESOURCE) return 0;
    const uint8_t *banks = *(const uint8_t *volatile *)(db + 0x118);
    return banks && !((uintptr_t)banks & 7u) &&
           __atomic_load_n(banks + 16u * NR_LANG_RESOURCE + 8u, __ATOMIC_ACQUIRE) == bank;
}

static const char *const *nr_strings(void) {
    /* The legacy test callback may request ASCII. It must never force a
     * non-ASCII table against an incompatible font. Production passes NULL. */
    if (g_nr_ops.use_zh && !g_nr_ops.use_zh()) return g_nr_str_en;
    if (!g_nr_lang_ptr || !g_nr_libobj_base) return g_nr_str_en;
    uint32_t lang = __atomic_load_n(g_nr_lang_ptr, __ATOMIC_ACQUIRE);
    if (lang == NR_LANG_ZH_CN && nr_active_font(NR_FONT_ZH_CN_ID, NR_BANK_ZH_CN))
        return g_nr_str_zh;
    if (lang == NR_LANG_JA && nr_active_font(NR_FONT_JA_ID, NR_BANK_JA))
        return g_nr_str_ja;
    return g_nr_str_en;
}

extern const char *ufl23_short_fallback(uint32_t rid);

static void nr_set_string_rid_hook(void *sprite, uint32_t rid) {
    if (rid >= NR_RID_BASE && rid < NR_RID_END && g_nr_orig_setstr_cstr) {
        uint32_t idx = rid - NR_RID_BASE;
        const char *s = nr_strings()[idx];
        __atomic_add_fetch(&g_nr_str_hits, 1u, __ATOMIC_RELAXED);
        g_nr_orig_setstr_cstr(sprite, s);
        return;
    }
    if ((rid == 0x0200A754u || rid == 0x0200A7B9u) && g_nr_orig_setstr_cstr) {
        const char *fb = ufl23_short_fallback(rid);
        if (fb && fb[0]) {
            g_nr_orig_setstr_cstr(sprite, fb);
            return;
        }
    }
    if (g_nr_orig_setstr_rid) {
        g_nr_orig_setstr_rid(sprite, rid);
    }
}

static uint32_t nr_unlocked(void) { return 0; }

static uint32_t nr_row_en(uint32_t r) {
    if (!g_nr_ops.row_enabled) return 1u;
    return g_nr_ops.row_enabled(r) ? 1u : 0u;
}

static uint32_t nr_get_cb(uint32_t r) {
    if (!g_nr_ops.get_idx) return 0u;
    uint32_t v = g_nr_ops.get_idx(r);
    return (v < g_nr_row_sizes[r]) ? v : 0u;
}

static uint32_t nr_set_cb(uint32_t r, uint32_t idx) {
    if (idx < g_nr_row_sizes[r] && g_nr_ops.set_idx) {
        if (g_nr_ops.set_idx(r, idx)) {
            __atomic_add_fetch(&g_nr_commits[r], 1u, __ATOMIC_RELAXED);
        }
    }
    return 0u;
}

static uint32_t nr_apply_cb(uint32_t r, uint32_t opt_id) {
    if (opt_id >= NR_FIRST_OPT && opt_id < NR_FIRST_OPT + NR_CHOICES) {
        uint32_t k = opt_id - NR_FIRST_OPT;
        if (g_nr_parents[k].owner == NR_FIRST_ITEM + r) {
            uint32_t idx = k - g_nr_row_base[r];
            if (idx < g_nr_row_sizes[r]) (void)nr_set_cb(r, idx);
        }
    }
    return 0u;
}

static uint32_t nr_opt_en(uint32_t r, uint32_t idx) {
    if (!g_nr_ops.opt_allowed) return 1u;
    return g_nr_ops.opt_allowed(r, idx) ? 1u : 0u;
}

#define NR_ROW_CB(N) \
    static uint32_t nr_en_##N(void) { return nr_row_en(N); } \
    static uint32_t nr_get_##N(void) { return nr_get_cb(N); } \
    static uint32_t nr_set_##N(uint32_t v) { return nr_set_cb(N, v); } \
    static uint32_t nr_sel_##N(uint32_t id) { return nr_apply_cb(N, id); }
NR_ROW_CB(0) NR_ROW_CB(1) NR_ROW_CB(2) NR_ROW_CB(3) NR_ROW_CB(4) NR_ROW_CB(5)
NR_ROW_CB(6)
NR_ROW_CB(7)
NR_ROW_CB(8)
NR_ROW_CB(9)
NR_ROW_CB(10)
NR_ROW_CB(11)
NR_ROW_CB(12)
#if ENABLE_PTP_TURBO
NR_ROW_CB(13)
#endif
#undef NR_ROW_CB

#if ENABLE_PTP_TURBO
static const nr_get_fn g_nr_en_fns[NR_ROWS]  = { nr_en_0,  nr_en_1,  nr_en_2,  nr_en_3,  nr_en_4,  nr_en_5, nr_en_6, nr_en_7, nr_en_8, nr_en_9, nr_en_10, nr_en_11, nr_en_12, nr_en_13 };
static const nr_get_fn g_nr_get_fns[NR_ROWS] = { nr_get_0, nr_get_1, nr_get_2, nr_get_3, nr_get_4, nr_get_5, nr_get_6, nr_get_7, nr_get_8, nr_get_9, nr_get_10, nr_get_11, nr_get_12, nr_get_13 };
static const nr_set_fn g_nr_set_fns[NR_ROWS] = { nr_set_0, nr_set_1, nr_set_2, nr_set_3, nr_set_4, nr_set_5, nr_set_6, nr_set_7, nr_set_8, nr_set_9, nr_set_10, nr_set_11, nr_set_12, nr_set_13 };
static const nr_set_fn g_nr_sel_fns[NR_ROWS] = { nr_sel_0, nr_sel_1, nr_sel_2, nr_sel_3, nr_sel_4, nr_sel_5, nr_sel_6, nr_sel_7, nr_sel_8, nr_sel_9, nr_sel_10, nr_sel_11, nr_sel_12, nr_sel_13 };
#else
static const nr_get_fn g_nr_en_fns[NR_ROWS]  = { nr_en_0,  nr_en_1,  nr_en_2,  nr_en_3,  nr_en_4,  nr_en_5, nr_en_6, nr_en_7, nr_en_8, nr_en_9, nr_en_10, nr_en_11, nr_en_12 };
static const nr_get_fn g_nr_get_fns[NR_ROWS] = { nr_get_0, nr_get_1, nr_get_2, nr_get_3, nr_get_4, nr_get_5, nr_get_6, nr_get_7, nr_get_8, nr_get_9, nr_get_10, nr_get_11, nr_get_12 };
static const nr_set_fn g_nr_set_fns[NR_ROWS] = { nr_set_0, nr_set_1, nr_set_2, nr_set_3, nr_set_4, nr_set_5, nr_set_6, nr_set_7, nr_set_8, nr_set_9, nr_set_10, nr_set_11, nr_set_12 };
static const nr_set_fn g_nr_sel_fns[NR_ROWS] = { nr_sel_0, nr_sel_1, nr_sel_2, nr_sel_3, nr_sel_4, nr_sel_5, nr_sel_6, nr_sel_7, nr_sel_8, nr_sel_9, nr_sel_10, nr_sel_11, nr_sel_12 };
#endif

#define NR_OPT_CB(K, R, J) static uint32_t nr_oen_##K(void) { return nr_opt_en(R, J); }
NR_OPT_CB(0,0,0)  NR_OPT_CB(1,0,1)  NR_OPT_CB(2,0,2)  NR_OPT_CB(3,0,3)  NR_OPT_CB(4,0,4)  NR_OPT_CB(5,0,5)
NR_OPT_CB(6,1,0)  NR_OPT_CB(7,1,1)
NR_OPT_CB(8,2,0)  NR_OPT_CB(9,2,1)  NR_OPT_CB(10,2,2) NR_OPT_CB(11,2,3) NR_OPT_CB(12,2,4) NR_OPT_CB(13,2,5)
NR_OPT_CB(14,2,6) NR_OPT_CB(15,2,7) NR_OPT_CB(16,2,8)
NR_OPT_CB(17,3,0) NR_OPT_CB(18,3,1)
NR_OPT_CB(19,4,0) NR_OPT_CB(20,4,1)
NR_OPT_CB(21,5,0) NR_OPT_CB(22,5,1)
NR_OPT_CB(23,6,0)
NR_OPT_CB(24,6,1)
NR_OPT_CB(25,6,2)
NR_OPT_CB(26,7,0)
NR_OPT_CB(27,7,1)
NR_OPT_CB(28,8,0)
NR_OPT_CB(29,8,1)
NR_OPT_CB(30,8,2)
NR_OPT_CB(31,8,3)
NR_OPT_CB(32,8,4)
NR_OPT_CB(33,8,5)
NR_OPT_CB(34,8,6)
NR_OPT_CB(35,8,7)
NR_OPT_CB(36,8,8)
NR_OPT_CB(37,8,9)
NR_OPT_CB(38,8,10)
NR_OPT_CB(39,8,11)
NR_OPT_CB(40,8,12)
NR_OPT_CB(41,8,13)
NR_OPT_CB(42,8,14)
NR_OPT_CB(43,8,15)
NR_OPT_CB(44,9,0)
NR_OPT_CB(45,9,1)
NR_OPT_CB(46,9,2)
NR_OPT_CB(47,9,3)
NR_OPT_CB(48,9,4)
NR_OPT_CB(49,10,0)
NR_OPT_CB(50,10,1)
NR_OPT_CB(51,11,0)
NR_OPT_CB(52,11,1)
NR_OPT_CB(53,12,0)
NR_OPT_CB(54,12,1)
NR_OPT_CB(55,12,2)
NR_OPT_CB(56,12,3)
NR_OPT_CB(57,12,4)
NR_OPT_CB(58,12,5)
NR_OPT_CB(59,12,6)
NR_OPT_CB(60,12,7)
NR_OPT_CB(61,12,8)
NR_OPT_CB(62,12,9)
NR_OPT_CB(63,12,10)
NR_OPT_CB(64,12,11)
NR_OPT_CB(65,12,12)
NR_OPT_CB(66,12,13)
NR_OPT_CB(67,12,14)
NR_OPT_CB(68,12,15)
NR_OPT_CB(69,12,16)
NR_OPT_CB(70,12,17)
NR_OPT_CB(71,12,18)
NR_OPT_CB(72,12,19)
NR_OPT_CB(73,12,20)
NR_OPT_CB(74,12,21)
NR_OPT_CB(75,12,22)
NR_OPT_CB(76,12,23)
NR_OPT_CB(77,12,24)
NR_OPT_CB(78,12,25)
NR_OPT_CB(79,12,26)
NR_OPT_CB(80,12,27)
NR_OPT_CB(81,12,28)
NR_OPT_CB(82,12,29)
NR_OPT_CB(83,12,30)
NR_OPT_CB(84,12,31)
NR_OPT_CB(85,12,32)
NR_OPT_CB(86,12,33)
NR_OPT_CB(87,12,34)
NR_OPT_CB(88,12,35)
NR_OPT_CB(89,12,36)
NR_OPT_CB(90,12,37)
NR_OPT_CB(91,12,38)
NR_OPT_CB(92,12,39)
NR_OPT_CB(93,12,40)
NR_OPT_CB(94,12,41)
NR_OPT_CB(95,12,42)
NR_OPT_CB(96,12,43)
NR_OPT_CB(97,12,44)
NR_OPT_CB(98,12,45)
NR_OPT_CB(99,12,46)
NR_OPT_CB(100,12,47)
NR_OPT_CB(101,12,48)
NR_OPT_CB(102,12,49)
NR_OPT_CB(103,12,50)
NR_OPT_CB(104,12,51)
NR_OPT_CB(105,12,52)
NR_OPT_CB(106,12,53)
NR_OPT_CB(107,12,54)
NR_OPT_CB(108,12,55)
NR_OPT_CB(109,12,56)
NR_OPT_CB(110,12,57)
NR_OPT_CB(111,12,58)
NR_OPT_CB(112,12,59)
#if ENABLE_PTP_TURBO
NR_OPT_CB(113,13,0)
NR_OPT_CB(114,13,1)
#endif
#undef NR_OPT_CB

static const nr_get_fn g_nr_opt_en_fns[NR_CHOICES] = {
    nr_oen_0,  nr_oen_1,  nr_oen_2,  nr_oen_3,  nr_oen_4,  nr_oen_5,
    nr_oen_6,  nr_oen_7,
    nr_oen_8,  nr_oen_9,  nr_oen_10, nr_oen_11, nr_oen_12, nr_oen_13,
    nr_oen_14, nr_oen_15, nr_oen_16,
    nr_oen_17, nr_oen_18,
    nr_oen_19, nr_oen_20,
    nr_oen_21, nr_oen_22, nr_oen_23, nr_oen_24, nr_oen_25, nr_oen_26, nr_oen_27, nr_oen_28, nr_oen_29, nr_oen_30, nr_oen_31, nr_oen_32, nr_oen_33, nr_oen_34, nr_oen_35, nr_oen_36, nr_oen_37, nr_oen_38, nr_oen_39, nr_oen_40, nr_oen_41, nr_oen_42, nr_oen_43, nr_oen_44, nr_oen_45, nr_oen_46, nr_oen_47, nr_oen_48, nr_oen_49, nr_oen_50, nr_oen_51, nr_oen_52, nr_oen_53, nr_oen_54, nr_oen_55, nr_oen_56, nr_oen_57, nr_oen_58, nr_oen_59, nr_oen_60, nr_oen_61, nr_oen_62, nr_oen_63, nr_oen_64, nr_oen_65, nr_oen_66, nr_oen_67, nr_oen_68, nr_oen_69, nr_oen_70, nr_oen_71, nr_oen_72, nr_oen_73, nr_oen_74, nr_oen_75, nr_oen_76, nr_oen_77, nr_oen_78, nr_oen_79, nr_oen_80, nr_oen_81, nr_oen_82, nr_oen_83, nr_oen_84, nr_oen_85, nr_oen_86, nr_oen_87, nr_oen_88, nr_oen_89, nr_oen_90, nr_oen_91, nr_oen_92, nr_oen_93, nr_oen_94, nr_oen_95, nr_oen_96, nr_oen_97, nr_oen_98, nr_oen_99, nr_oen_100, nr_oen_101, nr_oen_102, nr_oen_103, nr_oen_104, nr_oen_105, nr_oen_106, nr_oen_107, nr_oen_108, nr_oen_109, nr_oen_110, nr_oen_111, nr_oen_112,
#if ENABLE_PTP_TURBO
    nr_oen_113, nr_oen_114,
#endif
};

/* Patch a single 8-byte GOT data pointer in appFw.so's non-executable RW/RELRO segment.
 * Strictly forbids PF_X pages and restores PROT_READ immediately if inside PT_GNU_RELRO. */
static int nr_patch_data_ptr(const NrElfBounds *e, uintptr_t slot_addr,
                             uintptr_t expected, uintptr_t replacement) {
    if (slot_addr < e->rw_lo || slot_addr + sizeof(uintptr_t) > e->rw_hi) return 0;
    if (e->rx_hi > e->rx_lo && slot_addr < e->rx_hi && slot_addr + sizeof(uintptr_t) > e->rx_lo) return 0;
    if ((slot_addr & 7u) != 0u) return 0;
    uintptr_t cur = __atomic_load_n((const uintptr_t *)slot_addr, __ATOMIC_ACQUIRE);
    if (cur != expected) return 0;

    int in_relro = (slot_addr >= e->relro_lo && slot_addr + sizeof(uintptr_t) <= e->relro_hi);
    if (!in_relro) {
        __atomic_store_n((uintptr_t *)slot_addr, replacement, __ATOMIC_RELEASE);
        return 1;
    }

    uintptr_t page = slot_addr & ~(uintptr_t)4095u;
    if (sc6(NR_SYS_MPROTECT, (i64)page, 4096, NR_PROT_READ | NR_PROT_WRITE, 0, 0, 0) != 0) return 0;
    __atomic_store_n((uintptr_t *)slot_addr, replacement, __ATOMIC_RELEASE);
    i64 rc = sc6(NR_SYS_MPROTECT, (i64)page, 4096, NR_PROT_READ, 0, 0, 0);
    return (rc == 0) ? 1 : 0;
}

static void nr_build_descriptors(void) {
    memset(g_nr_rows, 0, sizeof(g_nr_rows));
    memset(g_nr_opts, 0, sizeof(g_nr_opts));
    uint32_t k = 0;
    for (uint32_t i = 0; i < NR_ROWS; i++) {
        uint32_t *a = g_nr_rows[i].u;
        uint32_t title_rid = NR_RID_TITLE0 + i;
        g_nr_item_pairs[i] = (NrPair){ NR_FIRST_ITEM + i, 0u, &g_nr_rows[i] };
        a[0] = title_rid;
        a[1] = a[2] = a[4] = ~0u;
        a[3] = title_rid;
        a[5] = 0x968u;
        a[6] = a[7] = 0x20000001u;
        a[8] = 0x2d2u;
        a[9] = 0x487u;
        a[10] = 0x101u;
        for (uint32_t j = 11; j < 20; j++) a[j] = 0x10001u;
        a[20] = g_nr_row_sizes[i];
        nr_wr64(a, 88u, (uintptr_t)&g_nr_opts[k]);
        a[24] = ~0u;
        a[25] = 0x308au;
        a[26] = a[46] = 0x405du;
        a[47] = 0x968u;
        nr_wr64(a, 112u, (uintptr_t)g_nr_en_fns[i]);
        nr_wr64(a, 120u, (uintptr_t)g_nr_get_fns[i]);
        nr_wr64(a, 128u, (uintptr_t)g_nr_set_fns[i]);
        nr_wr64(a, 136u, (uintptr_t)g_nr_sel_fns[i]);
        nr_wr64(a, 168u, (uintptr_t)nr_unlocked);

        for (uint32_t j = 0; j < g_nr_row_sizes[i]; j++, k++) {
            uint32_t *v = g_nr_opts[k].u;
            uint32_t opt_rid = NR_RID_OPT0 + k;
            g_nr_opt_pairs[k] = (NrPair){ NR_FIRST_OPT + k, 0u, &g_nr_opts[k] };
            g_nr_parents[k]   = (NrParent){ NR_FIRST_OPT + k, NR_FIRST_ITEM + i };
            v[0] = NR_FIRST_OPT + k;
            v[1] = opt_rid;
            v[2] = v[4] = ~0u;
            v[3] = opt_rid;
            v[5] = 0x487u;
            v[6] = 0x101u;
            for (uint32_t t = 7; t < 16; t++) v[t] = 0x10001u;
            for (uint32_t t = 16; t < 20; t++) v[t] = ~0u;
            nr_wr64(v, 80u, (uintptr_t)g_nr_opt_en_fns[k]);
            v[22] = j;
            v[23] = 0x308au;
            v[24] = v[40] = 0x405du;
            nr_wr64(v, 144u, (uintptr_t)nr_unlocked);
        }
    }
}

/* Attempt to install the native Setup -> Extension Settings menu using pre-resolved
 * appFw.so and libObj.so load bases.
 * Returns:
 *   1  = installed (or already installed)
 *   0  = dictionaries not initialized yet (retry later)
 *  -1  = fingerprint mismatch / fail-closed (never retry; C-key panel stays active) */
static int a1_native_menu_try_install_bases(uintptr_t appfw_base, uintptr_t libobj_base,
                                            const A1NativeMenuOps *ops) {
    if (__atomic_load_n(&g_nr_installed, __ATOMIC_ACQUIRE)) return 1;
    if (!ops || !ops->get_idx || !ops->set_idx || !appfw_base || !libobj_base) return -1;

    NrElfBounds e;
    if (!nr_parse_appfw_elf(appfw_base, &e)) return -1;
    uintptr_t b = e.base;

    uintptr_t cnt_opt = *(volatile uintptr_t *)(b + NR_RVA_DICT_OPT + 40u);
    uintptr_t cnt_set = *(volatile uintptr_t *)(b + NR_RVA_DICT_SETTING + 40u);
    uintptr_t cnt_par = *(volatile uintptr_t *)(b + NR_RVA_DICT_PARENT + 40u);
    uintptr_t cnt_non = *(volatile uintptr_t *)(b + NR_RVA_DICT_NONSET + 40u);
    if (cnt_opt == 0u || cnt_set == 0u || cnt_par == 0u || cnt_non == 0u) return 0;

    if (cnt_opt != 5140u || cnt_set != 1338u || cnt_par != 5140u || cnt_non != 98u) return -1;
    if (*(const uint32_t *)(b + NR_RVA_INS_SETTING) != 0xa9bc7bfdu ||
        *(const uint32_t *)(b + NR_RVA_INS_PARENT)  != 0xa9bc7bfdu) return -1;

    uintptr_t got_tree_val = *(const uintptr_t *)(b + NR_RVA_GOT_TREE);
    if (got_tree_val != b + NR_RVA_STOCK_TREE) return -1;

    const uint8_t *stock_tree = (const uint8_t *)got_tree_val;
    if (nr_rd32(stock_tree) != 8u ||
        nr_rd32(stock_tree + NR_SETUP_OFF) != 7u ||
        nr_rd32(stock_tree + NR_SETUP_OFF + 8u) != 14u ||
        nr_rd32(stock_tree + NR_EXTRA_OFF - 568u) != 61u ||
        nr_rd32(stock_tree + NR_EXTRA_OFF - 568u + 16u) != 1025u) return -1;
    uintptr_t vis_ptr = 0;
    memcpy(&vis_ptr, stock_tree + NR_EXTRA_OFF - 568u + 24u, sizeof(vis_ptr));
    if (!vis_ptr) return -1;
    for (uint32_t i = 0; i < 568u; i++) {
        if (stock_tree[NR_EXTRA_OFF + i] != 0u) return -1;
    }

    void *sym_rid  = dlsym(RTLD_DEFAULT, "_ZN2ux6gfxeng10TextSprite9setStringEj");
    void *sym_cstr = dlsym(RTLD_DEFAULT, "_ZN2ux6gfxeng10TextSprite9setStringEPKc");
    if (!sym_rid || !sym_cstr) return -1;

    uintptr_t got_rid_slot = b + NR_RVA_GOT_SETSTR_RID;
    uintptr_t got_rid_cur  = *(const uintptr_t *)got_rid_slot;
    int rid_ok = (got_rid_cur == (uintptr_t)sym_rid) ||
                 (got_rid_cur >= b + NR_RVA_PLT_LO && got_rid_cur < b + NR_RVA_PLT_HI);
    if (!rid_ok) return -1;

    memcpy(g_nr_menu_tree, stock_tree, NR_TREE_BYTES);
    nr_wr32(g_nr_menu_tree + NR_SETUP_OFF + 8u, 15u);
    uint8_t *grp = g_nr_menu_tree + NR_EXTRA_OFF;
    nr_wr32(grp + 0u, NR_GROUP_ID);
    nr_wr32(grp + 4u, NR_RID_GROUP);
    nr_wr32(grp + 8u, NR_ROWS);
    for (uint32_t i = 0; i < NR_ROWS; i++) {
        uint8_t *item = grp + 16u + i * 24u;
#if ENABLE_PTP_TURBO
        static const u8 order[NR_ROWS]={0,6,1,2,3,4,5,7,11,8,12,9,10,13};
#else
        static const u8 order[NR_ROWS]={0,6,1,2,3,4,5,7,11,8,12,9,10};
#endif
        nr_wr32(item + 0u, NR_FIRST_ITEM + order[i]);
        memcpy(item + 8u, stock_tree + NR_EXTRA_OFF - 568u + 24u, 8u);
    }

    g_nr_ops = *ops;
    g_nr_appfw_base = b;
    nr_bind_locale(&e, libobj_base);
    g_nr_orig_setstr_rid  = (nr_setstr_rid_fn)sym_rid;
    g_nr_orig_setstr_cstr = (nr_setstr_cstr_fn)sym_cstr;
    nr_build_descriptors();

    if (!nr_patch_data_ptr(&e, got_rid_slot, got_rid_cur, (uintptr_t)nr_set_string_rid_hook)) {
        return -1;
    }

    ((nr_insert_fn)(b + NR_RVA_INS_OPTION))(b + NR_RVA_DICT_OPT, g_nr_opt_pairs, g_nr_opt_pairs + NR_CHOICES);
    ((nr_insert_fn)(b + NR_RVA_INS_PARENT))(b + NR_RVA_DICT_PARENT, g_nr_parents, g_nr_parents + NR_CHOICES);
    ((nr_insert_fn)(b + NR_RVA_INS_SETTING))(b + NR_RVA_DICT_SETTING, g_nr_item_pairs, g_nr_item_pairs + NR_ROWS);
    if (*(volatile uintptr_t *)(b + NR_RVA_DICT_OPT + 40u) != (5140u + NR_CHOICES) ||
        *(volatile uintptr_t *)(b + NR_RVA_DICT_SETTING + 40u) != (1338u + NR_ROWS) ||
        *(volatile uintptr_t *)(b + NR_RVA_DICT_PARENT + 40u) != (5140u + NR_CHOICES)) {
        (void)nr_patch_data_ptr(&e, got_rid_slot, (uintptr_t)nr_set_string_rid_hook, got_rid_cur);
        return -1;
    }
    for (uint32_t i = 0; i < NR_ROWS; i++) {
        if (((nr_find_fn)(b + NR_RVA_FIND_SETTING))(0u, NR_FIRST_ITEM + i) != (uintptr_t)&g_nr_rows[i]) {
            (void)nr_patch_data_ptr(&e, got_rid_slot, (uintptr_t)nr_set_string_rid_hook, got_rid_cur);
            return -1;
        }
    }

    if (!nr_patch_data_ptr(&e, b + NR_RVA_GOT_TREE, got_tree_val, (uintptr_t)g_nr_menu_tree)) {
        (void)nr_patch_data_ptr(&e, got_rid_slot, (uintptr_t)nr_set_string_rid_hook, got_rid_cur);
        return -1;
    }

    __atomic_store_n(&g_nr_installed, 1u, __ATOMIC_RELEASE);
    return 1;
}

#endif /* A1_UNIFIED_V2_NATIVE_MENU_BRIDGE_H */
