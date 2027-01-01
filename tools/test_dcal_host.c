/* Host unit tests for A1 DCL3 v3 parser, CP math/emitters, and EVF isolation. */
#define A1_DCAL_HOST_TEST 1

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/unified/ap/unified_dcal.c"
#include "../src/unified/cp_dcal/dcal_cp.c"

struct a1_dcal_cp_state g_dcal_host_state;
uint32_t g_dcal_host_732c;

static uint32_t last_gain[4];
static uint16_t last_mtx2[9];
static uint32_t last_mtx2_ch;
static uint16_t last_gamma[3 * 49];
static uint32_t last_gamma_ch;
static uint8_t  last_c4q[32];
static uint32_t last_enh_en;
static uint8_t  last_enh8[8];
static uint32_t last_cabc_en;
static uint32_t last_cabc_mode;
static uint8_t  last_cabc_p4[4];
static uint32_t last_cabc_sub_en;
static uint8_t  last_cabc_sub6[6];
static uint16_t last_ycc[9];
static uint32_t wr_counts[12];
static uint32_t mock_msg_sz = 16u;

static uint32_t mock_mmio_7328 = 0x00808080u;
static uint32_t mock_phys_ch[5] = { 1u, 1u, 1u, 0u, 0u };
static uint32_t mock_disp_active[5] = { 1u, 0u, 0u, 0u, 0u };
void host_wr_gain(uint32_t r, uint32_t g, uint32_t b, uint32_t ch) {
    wr_counts[0]++; last_gain[0]=r; last_gain[1]=g; last_gain[2]=b; last_gain[3]=ch;
    /* NOR-proven A1 4.00 WR_GAIN packing: [23:16]=B, [15:8]=G, [7:0]=R */
    mock_mmio_7328 = ((b & 0xFFu) << 16) | ((g & 0xFFu) << 8) | (r & 0xFFu);
}
void host_wr_mtx2(const uint16_t *m, uint32_t ch) {
    wr_counts[1]++; last_mtx2_ch=ch; memcpy(last_mtx2, m, sizeof(last_mtx2));
}
void host_wr_gamma(const uint16_t *g, uint32_t ch) {
    wr_counts[2]++; last_gamma_ch=ch; memcpy(last_gamma, g, sizeof(last_gamma));
}
void host_wr_chroma4q(const uint8_t *c, uint32_t ch) {
    (void)ch; wr_counts[3]++; memcpy(last_c4q, c, 32);
}
void host_wr_enh_en(uint32_t en, uint32_t ch) {
    (void)ch; wr_counts[4]++; last_enh_en=en;
}
void host_wr_enh8(const uint8_t *p, uint32_t ch) {
    (void)ch; wr_counts[5]++; memcpy(last_enh8, p, 8);
}
void host_wr_cabc_en(uint32_t en, uint32_t ch) {
    (void)ch; wr_counts[6]++; last_cabc_en=en;
}
void host_wr_cabc_mode(uint32_t m, uint32_t ch) {
    (void)ch; wr_counts[7]++; last_cabc_mode=m;
}
void host_wr_cabc_p4(const uint8_t *p, uint32_t ch) {
    (void)ch; wr_counts[8]++; memcpy(last_cabc_p4, p, 4);
}
void host_wr_cabc_sub_en(uint32_t en, uint32_t ch) {
    (void)ch; wr_counts[9]++; last_cabc_sub_en=en;
}
void host_wr_cabc_sub6(const uint8_t *p, uint32_t ch) {
    (void)ch; wr_counts[10]++; memcpy(last_cabc_sub6, p, 6);
}
void host_wr_ycc2rgb(const uint16_t *m, uint32_t ch) {
    (void)ch; wr_counts[11]++; memcpy(last_ycc, m, sizeof(last_ycc));
}
uint32_t host_msg_size(const void *msg) { (void)msg; return mock_msg_sz; }

uint32_t host_mmio_rd32(uint32_t addr) {
    if (addr >= A1_VPH_PHYS_CH_VA && addr < A1_VPH_PHYS_CH_VA + A1_VPH_DISP_COUNT * 4u) {
        return mock_phys_ch[(addr - A1_VPH_PHYS_CH_VA) / 4u];
    }
    if (addr >= A1_VPH_DISP_CTX_VA && addr < A1_VPH_DISP_CTX_VA + A1_VPH_DISP_COUNT * A1_VPH_DISP_STRIDE) {
        uint32_t off = addr - A1_VPH_DISP_CTX_VA;
        if ((off % A1_VPH_DISP_STRIDE) == 0u) return mock_disp_active[off / A1_VPH_DISP_STRIDE];
    }
    if (addr == 0xF42A7328u) return mock_mmio_7328;
    if (addr == 0xF42A732Cu) return g_dcal_host_732c;
    if (addr == 0xF42A7300u || addr == 0xF42A7308u) return (512u << 16);
    if (addr == 0xF42A7310u) return 512u;
    if (addr == 0xF42A7314u) return 1u;
    if (addr == 0xF42A7190u || addr == 0xF42A7194u) return (256u << 16) | 256u;
    if (addr == 0xF42A713Cu) return 1u << 4;
    if (addr == 0xF42A7200u) return 1u;
    if (addr == 0xF42A7208u) return 5u | (1u << 16) | (2u << 8);
    if (addr == 0xF42A7214u) return (3u << 16) | 4u;
    if (addr == 0xF42A7204u) return 0x123u;
    if (addr == 0xF42A7210u) return 1u | (5u << 24) | (5u << 16) | (1u << 12) | (3u << 8);
    if ((addr >= 0xF42A7400u && addr < 0xF42A7464u) ||
        (addr >= 0xF42A7480u && addr < 0xF42A74E4u) ||
        (addr >= 0xF42A7C00u && addr < 0xF42A7C64u)) {
        return (1000u << 16) | 1000u;
    }
    return 0u;
}

static void finalize_crc(uint8_t *buf) {
    uint32_t crc = dcal_crc32_ieee(buf + 16u, DCAL_FILE_SIZE - 16u);
    dcal_put32(buf + 12u, crc);
}

static uint8_t *read_file_all(const char *path, uint32_t *out_len) {
    FILE *f = fopen(path, "rb");
    assert(f != NULL);
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    assert(sz > 0);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    assert(buf != NULL);
    assert(fread(buf, 1, (size_t)sz, f) == (size_t)sz);
    fclose(f);
    *out_len = (uint32_t)sz;
    return buf;
}

static void test_parser(void) {
    struct a1_dcal_profile lcd;
    uint32_t master = 99u;
    uint8_t raw[DCAL_FILE_SIZE];
    memset(raw, 0, sizeof(raw));
    dcal_put32(raw + 0, DCAL_FILE_MAGIC);
    dcal_put32(raw + 4, DCAL_FILE_VERSION);
    dcal_put32(raw + 8, DCAL_FILE_SIZE);
    dcal_put32(raw + 16, 1u);
    dcal_put32(raw + 32, DCAL_F_ENABLE | DCAL_F_GAIN | DCAL_F_MTX2 | DCAL_F_GAMMA_SCALE |
                         DCAL_F_VPH_CABC_CUSTOM | DCAL_F_VPH_CABC_SUB | DCAL_F_YCC2RGB_CUSTOM);
    /* gain_q8 = 256, 200, 150 */
    raw[36] = 0x00; raw[37] = 0x01;
    raw[38] = 200;  raw[39] = 0;
    raw[40] = 150;  raw[41] = 0;
    /* mtx2 identity Q9=512 */
    raw[42] = 0x00; raw[43] = 0x02;
    raw[50] = 0x00; raw[51] = 0x02;
    raw[58] = 0x00; raw[59] = 0x02;
    /* gamma = 1024 */
    for (uint32_t i = 0; i < 3u * 49u; ++i) {
        raw[60 + i * 2] = 0x00;
        raw[61 + i * 2] = 0x04;
    }
    /* cabc custom valid */
    raw[32 + 382] = 1; raw[32 + 383] = 3;
    raw[32 + 384] = 2; raw[32 + 385] = 10; raw[32 + 386] = 20; raw[32 + 387] = 30;
    /* cabc sub valid */
    raw[32 + 388] = 1; raw[32 + 389] = 4; raw[32 + 390] = 5; raw[32 + 391] = 2; raw[32 + 392] = 3;
    raw[32 + 394] = 0xFF; raw[32 + 395] = 0x01; /* 511 */
    /* ycc2rgb valid */
    raw[32 + 396] = 0x00; raw[32 + 397] = 0x01;
    finalize_crc(raw);

    assert(a1_dcal_parse(raw, sizeof(raw), &lcd, &master) == 0);
    assert(master == 1u);
    assert(lcd.gain_q8[0] == 256u && lcd.gain_q8[1] == 200u && lcd.gain_q8[2] == 150u);
    assert(lcd.vph_cabc_sub_thr == 511u);

    /* Reject bad size */
    assert(a1_dcal_parse(raw, 800u, &lcd, &master) == -1);
    /* Reject DCL2 magic */
    uint8_t bad[DCAL_FILE_SIZE];
    memcpy(bad, raw, sizeof(bad));
    dcal_put32(bad, 0x324C4344u);
    assert(a1_dcal_parse(bad, sizeof(bad), &lcd, &master) == -1);
    /* Reject bad CRC */
    memcpy(bad, raw, sizeof(bad));
    bad[200] ^= 0x55u;
    assert(a1_dcal_parse(bad, sizeof(bad), &lcd, &master) == -1);
    /* Reject out-of-range gain */
    memcpy(bad, raw, sizeof(bad));
    bad[36] = 0; bad[37] = 0;
    finalize_crc(bad);
    assert(a1_dcal_parse(bad, sizeof(bad), &lcd, &master) == -1);
    /* Reject out-of-range cabc_sub_thr (512) */
    memcpy(bad, raw, sizeof(bad));
    bad[32 + 394] = 0; bad[32 + 395] = 2;
    finalize_crc(bad);
    assert(a1_dcal_parse(bad, sizeof(bad), &lcd, &master) == -1);

    /* Parse both generated sample files */
    uint32_t slen = 0;
    uint8_t *tint = read_file_all("dcal-samples/DCAL_TINT_SMOKE.BIN", &slen);
    assert(slen == DCAL_FILE_SIZE && a1_dcal_parse(tint, slen, &lcd, &master) == 0);
    assert(master == 1u && lcd.flags == (DCAL_F_ENABLE | DCAL_F_GAIN));
    assert(lcd.gain_q8[0] == 256u && lcd.gain_q8[1] == 224u && lcd.gain_q8[2] == 176u);
    free(tint);

    uint8_t *byp = read_file_all("dcal-samples/DCAL_BYPASS_CABC_OFF.BIN", &slen);
    assert(slen == DCAL_FILE_SIZE && a1_dcal_parse(byp, slen, &lcd, &master) == 0);
    assert(master == 1u);
    assert((lcd.flags & (DCAL_F_CHROMA4Q_BYPASS | DCAL_F_ENH8_BYPASS | DCAL_F_VPH_CABC_BYPASS | DCAL_F_YCC2RGB_BT709)) ==
           (DCAL_F_CHROMA4Q_BYPASS | DCAL_F_ENH8_BYPASS | DCAL_F_VPH_CABC_BYPASS | DCAL_F_YCC2RGB_BT709));
    free(byp);
}

static void test_cp_math_and_evf_isolation(void) {
    memset(&g_dcal_host_state, 0, sizeof(g_dcal_host_state));
    memset(wr_counts, 0, sizeof(wr_counts));
    struct a1_dcal_cp_state *d = &g_dcal_host_state;
    d->magic = DCAL_FILE_MAGIC;
    d->version = DCAL_FILE_VERSION;
    d->cfg_seq = 2u;
    d->flags = DCAL_F_ENABLE | DCAL_F_GAIN | DCAL_F_MTX2 | DCAL_F_GAMMA_SCALE |
               DCAL_F_CHROMA4Q_BYPASS | DCAL_F_ENH8_BYPASS | DCAL_F_VPH_CABC_BYPASS |
               DCAL_F_YCC2RGB_BT709;
    d->gain_q8[0] = 256u; d->gain_q8[1] = 128u; d->gain_q8[2] = 512u;
    /* MTX2: row-major 2x on R, -1x on G (s11 clamp), 0.5x on B */
    d->mtx2[0] = 1023; d->mtx2[1] = 0;    d->mtx2[2] = 0;
    d->mtx2[3] = 0;    d->mtx2[4] = -512; d->mtx2[5] = 0;
    d->mtx2[6] = 0;    d->mtx2[7] = 0;    d->mtx2[8] = 256;
    for (uint32_t i = 0; i < 3u * 49u; ++i) d->gamma[i / 49u][i % 49u] = 512u; /* 0.5x */

    uint16_t stock_mtx[9];
    memset(stock_mtx, 0, sizeof(stock_mtx));
    /* column-major hw[col*3+row] = M[row][col]: identity Q9=512 */
    stock_mtx[0] = 512u; stock_mtx[4] = 512u; stock_mtx[8] = 512u;
    /* non-diagonal test: hw[1*3+0]=256 (row0 col1) */
    stock_mtx[3] = 256u;
    uint16_t stock_gam[3 * 49];
    for (uint32_t i = 0; i < 3u * 49u; ++i) stock_gam[i] = 1000u;
    uint8_t stock_c4q[32]; memset(stock_c4q, 0x55, 32);
    uint8_t stock_enh8[8]; memset(stock_enh8, 0x77, 8);
    uint8_t stock_p4[4] = { 1, 2, 3, 4 };
    uint8_t stock_sub6[6] = { 0x34, 0x01, 5, 5, 1, 3 };
    uint16_t stock_ycc[9] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };

    /* 1. Feed LCD (phys_ch=1, disp=0) */
    mock_disp_active[0] = 1u; mock_disp_active[1] = 0u; mock_disp_active[2] = 0u;
    g_dcal_host_732c = 0x400u;
    dcal_cp_on_rgb_gain(100, 200, 200, 1u, 0u);
    assert(last_gain[0] == 100u && last_gain[1] == 100u && last_gain[2] == 255u); /* clamped to 255 */

    dcal_cp_on_mtx2(stock_mtx, 1u, 0u);
    assert(dcal_sext_s11(last_mtx2[0]) == 1023);
    assert(dcal_sext_s11(last_mtx2[3]) == 512);  /* (1023*256 + 256)>>9 = 512 */
    assert(dcal_sext_s11(last_mtx2[4]) == -512);
    assert(dcal_sext_s11(last_mtx2[8]) == 256);

    dcal_cp_on_gamma(stock_gam, 1u, 0u);
    assert(last_gamma[0] == 500u && last_gamma[146] == 500u);

    dcal_cp_on_chroma4q(stock_c4q, 1u, 0u);
    assert(last_c4q[0] == 0x40u && last_c4q[8] == 0x00u && last_c4q[16] == 0x40u && last_c4q[24] == 0x00u);
    dcal_cp_on_enh_en(1u, 1u, 0u);
    assert(last_enh_en == 0u);
    dcal_cp_on_enh8(stock_enh8, 1u, 0u);
    assert(last_enh8[0] == 0u && last_enh8[7] == 0u);
    dcal_cp_on_cabc_en(1u, 1u, 0u);
    assert(last_cabc_en == 0u);
    dcal_cp_on_cabc_mode(5u, 1u, 0u);
    assert(last_cabc_mode == 0u);
    dcal_cp_on_cabc_p4(stock_p4, 1u, 0u);
    assert(last_cabc_p4[0] == 0 && last_cabc_p4[2] == 0x10 && last_cabc_p4[3] == 0x20);
    dcal_cp_on_cabc_sub_en(1u, 1u, 0u);
    assert(last_cabc_sub_en == 1u); /* SUB flag not set -> stock passthrough */
    dcal_cp_on_cabc_sub6(stock_sub6, 1u, 0u);
    assert(memcmp(last_cabc_sub6, stock_sub6, 6) == 0);
    dcal_cp_on_ycc2rgb(stock_ycc, 1u, 0u);
    assert(last_ycc[0] == 0x100u && last_ycc[4] == 0x7D0u && last_ycc[6] == 0x193u);
    assert(d->stock_valid_mask == 0x0FFFu);
    assert(d->evf_active == 0u);
    assert(d->dbg_lcd_732c == 0x400u);

    /* 2. Switch to EVF (phys_ch=1, disp=2): all 12 hooks MUST pass stock untouched! */
    mock_disp_active[0] = 0u; mock_disp_active[2] = 1u;
    g_dcal_host_732c = 0x500u;
    dcal_cp_on_rgb_gain(11, 22, 33, 1u, 2u);
    assert(last_gain[0] == 11u && last_gain[1] == 22u && last_gain[2] == 33u);
    dcal_cp_on_mtx2(stock_mtx, 1u, 2u);
    assert(memcmp(last_mtx2, stock_mtx, sizeof(stock_mtx)) == 0);
    dcal_cp_on_gamma(stock_gam, 1u, 2u);
    assert(last_gamma[0] == 1000u);
    dcal_cp_on_chroma4q(stock_c4q, 1u, 2u);
    assert(last_c4q[0] == 0x55u);
    dcal_cp_on_enh_en(1u, 1u, 2u);
    assert(last_enh_en == 1u);
    dcal_cp_on_enh8(stock_enh8, 1u, 2u);
    assert(last_enh8[0] == 0x77u);
    dcal_cp_on_cabc_en(1u, 1u, 2u);
    assert(last_cabc_en == 1u);
    dcal_cp_on_cabc_mode(5u, 1u, 2u);
    assert(last_cabc_mode == 5u);
    dcal_cp_on_cabc_p4(stock_p4, 1u, 2u);
    assert(memcmp(last_cabc_p4, stock_p4, 4) == 0);
    dcal_cp_on_cabc_sub_en(0u, 1u, 2u);
    assert(last_cabc_sub_en == 0u);
    dcal_cp_on_cabc_sub6(stock_sub6, 1u, 2u);
    assert(memcmp(last_cabc_sub6, stock_sub6, 6) == 0);
    dcal_cp_on_ycc2rgb(stock_ycc, 1u, 2u);
    assert(memcmp(last_ycc, stock_ycc, sizeof(stock_ycc)) == 0);
    assert(d->evf_active == 1u);
    assert(d->dbg_evf_732c == 0x500u);

    /* 3. IPC apply while EVF active MUST NOT touch VPH P1 */
    uint32_t before_gain_cnt = wr_counts[0];
    uint8_t ipc[16] = { 0xE7, 'D', 'C', 'L', '3', 1, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0 };
    dcal_cp_on_ipc_msg(ipc);
    assert(wr_counts[0] == before_gain_cnt);
    assert(d->applied_seq == 7u);

    /* 4. Return to LCD, disable via flags=0, IPC apply MUST restore stock gain/gamma/cabc */
    mock_disp_active[0] = 1u; mock_disp_active[2] = 0u;
    g_dcal_host_732c = 0x400u;
    d->evf_active = 0u;
    d->flags = 0u;
    ipc[8] = 8;
    dcal_cp_on_ipc_msg(ipc);
    assert(wr_counts[0] == before_gain_cnt + 1u);
    assert(last_gain[0] == 100u && last_gain[1] == 200u && last_gain[2] == 200u);
    assert(last_gamma[0] == 1000u);
    assert(last_cabc_en == 1u && last_cabc_mode == 5u);
    assert(d->applied_seq == 8u);
}

static void test_mmio_stock_seed_on_ipc(void) {
    struct a1_dcal_cp_state *d = &g_dcal_host_state;
    memset(d, 0, sizeof(*d));
    memset(wr_counts, 0, sizeof(wr_counts));
    /* NOR-proven 0xF42A7328 packing: B=0x70 (112), G=0x80 (128), R=0x90 (144) */
    mock_mmio_7328 = 0x00708090u;
    g_dcal_host_732c = 0x400u;

    d->magic = DCAL_FILE_MAGIC;
    d->version = DCAL_FILE_VERSION;
    d->flags = DCAL_F_ENABLE | DCAL_F_GAIN;
    d->gain_q8[0] = 256u;
    d->gain_q8[1] = 224u;
    d->gain_q8[2] = 176u;

    /* 1. Cold boot directly into EVF (disp=2 active, no prior VPH hook):
     * MUST detect EVF via firmware display-state table, set evf_active=1,
     * and NOT seed MMIO or touch VPH P1 while still ACKing IPC.
     */
    mock_disp_active[0] = 0u; mock_disp_active[1] = 0u; mock_disp_active[2] = 1u;
    uint8_t ipc[16] = { 0xE7, 'D', 'C', 'L', '3', 1, 0, 0, 40, 0, 0, 0, 0, 0, 0, 0 };
    dcal_cp_on_ipc_msg(ipc);
    assert(d->evf_active == 1u);
    assert(d->stock_valid_mask == 0u);
    for (uint32_t i = 0; i < 12u; ++i) assert(wr_counts[i] == 0u);
    assert(d->applied_seq == 40u);

    /* 2. Cold boot undetermined / display transitioning (all inactive): MUST fail-closed. */
    mock_disp_active[0] = 0u; mock_disp_active[1] = 0u; mock_disp_active[2] = 0u;
    d->evf_active = 0u;
    ipc[8] = 41;
    dcal_cp_on_ipc_msg(ipc);
    assert(d->stock_valid_mask == 0u);
    for (uint32_t i = 0; i < 12u; ++i) assert(wr_counts[i] == 0u);
    assert(d->applied_seq == 41u);

    /* 3. Cold boot directly into LCD (disp=0 exclusively active on phys_ch=1,
     * even with zero prior VPH hooks): safely seeds missing MMIO stock and applies live!
     */
    mock_disp_active[0] = 1u; mock_disp_active[1] = 0u; mock_disp_active[2] = 0u;
    ipc[8] = 42;
    dcal_cp_on_ipc_msg(ipc);

    assert(d->evf_active == 0u);
    assert(d->stock_valid_mask == 0x0FFFu);
    assert(d->stock_gain[0] == 0x90u && d->stock_gain[1] == 0x80u && d->stock_gain[2] == 0x70u);
    assert(wr_counts[0] == 1u);
    assert(last_gain[0] == 144u && last_gain[1] == 112u && last_gain[2] == 77u && last_gain[3] == 1u);
    assert(d->dbg_mmio_7328 == ((77u << 16) | (112u << 8) | 144u));
    assert(d->dbg_mmio_7300[0] == (512u << 16));
    assert(d->dbg_mmio_7300[5] == 1u);
    assert(d->applied_seq == 42u);
}

int main(void) {
    test_parser();
    test_cp_math_and_evf_isolation();
    test_mmio_stock_seed_on_ipc();
    printf("ALL DCAL HOST TESTS PASSED\n");
    return 0;
}
