#include <stdint.h>
typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
#define PRECAP_DEFAULT_WIN_MS 500u
enum {
    HUD_SPRITE_CAP             = 64u,
    HUD_SHOW_DURATION_MS       = 2000u,
    HUD_EVT_RING_CAP           = 32u,

    HUD_MODE_OFF               = 0u,
    HUD_MODE_100MS             = 1u,
    HUD_MODE_300MS             = 2u,
    HUD_MODE_500MS             = 3u,
    HUD_MODE_700MS             = 4u,
    HUD_MODE_1000MS            = 5u,
};
struct hud_color4 { u8 r; u8 g; u8 b; u8 a; };
static u32 normalize_win_ms(u32 v) {
    if (v == 100u || v == 300u || v == 500u || v == 700u || v == 1000u) return v;
    return PRECAP_DEFAULT_WIN_MS;
}

static u32 next_win_ms(u32 cur) {
    if (cur == 100u)  return 300u;
    if (cur == 300u)  return 500u;
    if (cur == 500u)  return 700u;
    if (cur == 700u)  return 1000u;
    if (cur == 1000u) return 100u;
    return PRECAP_DEFAULT_WIN_MS;
}

static inline u32 hud_mode_from_cfg(u32 enabled, u32 win_ms) {
    if (!enabled) return HUD_MODE_OFF;
    if (win_ms == 100u)  return HUD_MODE_100MS;
    if (win_ms == 300u)  return HUD_MODE_300MS;
    if (win_ms == 500u)  return HUD_MODE_500MS;
    if (win_ms == 700u)  return HUD_MODE_700MS;
    if (win_ms == 1000u) return HUD_MODE_1000MS;
    return HUD_MODE_500MS;
}
struct hud_rect_spec {
    u16 x, y, w, h;
    struct hud_color4 col;
};

static void hud_add_rect(struct hud_rect_spec *arr, u32 *cnt,
                         u32 x, u32 y, u32 w, u32 h, struct hud_color4 col) {
    if (*cnt >= HUD_SPRITE_CAP) return;
    /* Hard clamp inside verified safe bottom zone: Landscape [190,450)x[374,428) OR Portrait [110,370)x[510,564) */
    int in_land = (x >= 190u && y >= 374u && x + w <= 450u && y + h <= 428u);
    int in_port = (x >= 110u && y >= 510u && x + w <= 370u && y + h <= 564u);
    if (w == 0u || h == 0u || (!in_land && !in_port)) return;
    struct hud_rect_spec *r = &arr[(*cnt)++];
    r->x = (u16)x; r->y = (u16)y; r->w = (u16)w; r->h = (u16)h;
    r->col = col;
}

/* Crisp 16x22 pixel-art stroke glyphs (stroke=4px, 1..5 rects per glyph, total <= 47 <= 64 rects) */
static void hud_draw_glyph(struct hud_rect_spec *arr, u32 *cnt, char ch,
                           u32 x, u32 y, struct hud_color4 c) {
    const u32 w = 16u, h = 22u, t = 4u, ym = y + 9u, yb = y + h - t;
    switch (ch) {
    case 'P':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - t, t, c);
        hud_add_rect(arr, cnt, x + t, ym, w - t, t, c);
        hud_add_rect(arr, cnt, x + w - t, y + t, t, ym - y - t, c);
        break;
    case 'R':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - t, t, c);
        hud_add_rect(arr, cnt, x + t, ym, w - t, t, c);
        hud_add_rect(arr, cnt, x + w - t, y + t, t, ym - y - t, c);
        hud_add_rect(arr, cnt, x + w - t, ym + t, t, h - (ym + t - y), c);
        break;
    case 'E':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - t, t, c);
        hud_add_rect(arr, cnt, x + t, ym, w - t - 2u, t, c);
        hud_add_rect(arr, cnt, x + t, yb, w - t, t, c);
        break;
    case 'C':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - t, t, c);
        hud_add_rect(arr, cnt, x + t, yb, w - t, t, c);
        break;
    case 'A':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + w - t, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - 2u * t, t, c);
        hud_add_rect(arr, cnt, x + t, ym, w - 2u * t, t, c);
        break;
    case '0':
    case 'O':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + w - t, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - 2u * t, t, c);
        hud_add_rect(arr, cnt, x + t, yb, w - 2u * t, t, c);
        break;
    case '1':
        hud_add_rect(arr, cnt, x + 6u, y, t, h, c);
        hud_add_rect(arr, cnt, x + 2u, y + 2u, 4u, t, c);
        hud_add_rect(arr, cnt, x + 2u, yb, 12u, t, c);
        break;
    case '3':
        hud_add_rect(arr, cnt, x, y, w, t, c);
        hud_add_rect(arr, cnt, x + 2u, ym, w - 2u, t, c);
        hud_add_rect(arr, cnt, x, yb, w, t, c);
        hud_add_rect(arr, cnt, x + w - t, y + t, t, h - 2u * t, c);
        break;
    case '5':
        hud_add_rect(arr, cnt, x, y, w, t, c);
        hud_add_rect(arr, cnt, x, y + t, t, ym - y - t, c);
        hud_add_rect(arr, cnt, x, ym, w, t, c);
        hud_add_rect(arr, cnt, x + w - t, ym + t, t, yb - ym - t, c);
        hud_add_rect(arr, cnt, x, yb, w, t, c);
        break;
    case '7':
        hud_add_rect(arr, cnt, x, y, w, t, c);
        hud_add_rect(arr, cnt, x + w - t, y + t, t, h - t, c);
        break;
    case 's': {
        /* Distinct short lowercase 's' (12x14 px, bottom-aligned, 3px strokes) so it NEVER looks like '5'! */
        const u32 sy = y + 8u, st = 3u;
        hud_add_rect(arr, cnt, x + 2u, sy,      10u, st, c);
        hud_add_rect(arr, cnt, x,      sy + 2u, st,  4u, c);
        hud_add_rect(arr, cnt, x + 2u, sy + 5u,  8u, st, c);
        hud_add_rect(arr, cnt, x + 9u, sy + 7u, st,  5u, c);
        hud_add_rect(arr, cnt, x,      sy + 11u, 10u, st, c);
        break;
    }
    case 'F':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - t, t, c);
        hud_add_rect(arr, cnt, x + t, ym, w - t - 2u, t, c);
        break;
    case '.':
        hud_add_rect(arr, cnt, x, yb, t, t, c);
        break;
    default:
        break;
    }
}

/* Host adapter: return rectangles instead of drawing on camera. */
static u32 layout(struct hud_rect_spec *rects, u32 mode_idx, u32 ox, u32 oy) {
    u32 cnt = 0u;
    int is_on = (mode_idx != HUD_MODE_OFF);
    struct hud_color4 col_border = is_on ? (struct hud_color4){255u, 153u, 0u, 255u}
                                         : (struct hud_color4){128u, 128u, 128u, 255u};
    struct hud_color4 col_bg     = {20u, 20u, 20u, 255u};
    struct hud_color4 col_white  = {245u, 245u, 245u, 255u};
    struct hud_color4 col_val    = is_on ? (struct hud_color4){255u, 160u, 0u, 255u}
                                         : (struct hud_color4){165u, 165u, 165u, 255u};
    struct hud_color4 col_dim    = {68u, 68u, 68u, 255u};

    /* Card background + Sony-orange left accent pill (260x54 px anchored at (ox, oy)) */
    hud_add_rect(rects, &cnt, ox +   0u, oy +  0u, 260u, 54u, col_border);
    hud_add_rect(rects, &cnt, ox +   2u, oy +  2u, 256u, 50u, col_bg);
    hud_add_rect(rects, &cnt, ox +   8u, oy +  8u,   6u, 38u, col_border);

    /* "PRECAP" label (ox+24..ox+140, oy+9..oy+31) */
    static const char lbl[6] = {'P', 'R', 'E', 'C', 'A', 'P'};
    for (u32 i = 0u; i < 6u; ++i) {
        hud_draw_glyph(rects, &cnt, lbl[i], ox + 24u + i * 20u, oy + 9u, col_white);
    }

    /* Value text: "0.1s" / "0.3s" / "0.5s" / "0.7s" / "1.0s" / "OFF" */
    struct hud_color4 col_unit = {220u, 225u, 230u, 255u};
    if (mode_idx == HUD_MODE_OFF) {
        hud_draw_glyph(rects, &cnt, 'O', ox + 158u, oy + 9u, col_val);
        hud_draw_glyph(rects, &cnt, 'F', ox + 178u, oy + 9u, col_val);
        hud_draw_glyph(rects, &cnt, 'F', ox + 198u, oy + 9u, col_val);
    } else {
        char d0 = '0', d1 = '5';
        if (mode_idx == HUD_MODE_100MS)       { d0 = '0'; d1 = '1'; }
        else if (mode_idx == HUD_MODE_300MS)  { d0 = '0'; d1 = '3'; }
        else if (mode_idx == HUD_MODE_500MS)  { d0 = '0'; d1 = '5'; }
        else if (mode_idx == HUD_MODE_700MS)  { d0 = '0'; d1 = '7'; }
        else if (mode_idx == HUD_MODE_1000MS) { d0 = '1'; d1 = '0'; }
        hud_draw_glyph(rects, &cnt, d0,  ox + 154u, oy + 9u, col_val);
        hud_draw_glyph(rects, &cnt, '.', ox + 174u, oy + 9u, col_val);
        hud_draw_glyph(rects, &cnt, d1,  ox + 182u, oy + 9u, col_val);
        hud_draw_glyph(rects, &cnt, 's', ox + 203u, oy + 9u, col_unit);
    }

    /* 5 duration pips below text (1..5 lit orange for 0.1s..1.0s, 0 lit for OFF; max total rects = 47 <= 64) */
    u32 lit = (mode_idx <= HUD_MODE_1000MS) ? mode_idx : 0u;
    for (u32 p = 0u; p < 5u; ++p) {
        hud_add_rect(rects, &cnt, ox + 24u + p * 39u, oy + 41u, 30u, 4u, (p < lit) ? col_border : col_dim);
    }
    return cnt;
}
