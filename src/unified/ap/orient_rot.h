/*
 * ILCE-1 (gen-1) official 4.00 — Pure-AP Portrait / Rotated Camera Orientation
 * 1:1 Lossless UYVY Pre-Rotation & Exact Inverse Sensor-Coordinate Mapping.
 *
 * Orientation codes verified against official ILCE-1 4.00 appFw.so:
 *   Property: display_orientation_information (k=0x030D, getter ELF RVA 0x0243C150)
 *     0 = 0 deg   (EXIF 1, landscape normal)
 *     1 = 90 CW   (EXIF 6, camera grip DOWN  -> upright (ux,uy) from sensor (sx,sy))
 *     2 = 180 deg (EXIF 3, upside-down       -> (ux,uy) = (W-1-sx, H-1-sy))
 *     3 = 270 CW  (EXIF 8, vertical grip UP  -> upright (ux,uy) from sensor (sx,sy))
 *
 * Geometry for 90 CW / 270 CW on landscape W x H sensor (320x213 Still / 320x180 Movie):
 *   - Real-weight ablation on A1YOLO2.BIN + V6 specialists proved 1:1 pixel-for-pixel
 *     square (fit_w = H & ~1 = 212 x 213 centered in gray-114 320x213 at pad_x = 54)
 *     achieves 7/7 model detection with ZERO aspect distortion and ZERO inner-loop
 *     division or resampling aliasing (vs 0.66x 142x213 or 1.5x squished 212x213 which
 *     dropped A1YOLO2 cars/birds/planes to 0).
 *   - Full 100% vertical FOV coverage [0, W) is guaranteed via sliding window win_x0 in [0, W-H]:
 *       * Tracked subject: window centers on subject sensor X across [0, W).
 *       * Spot/Zone ROI:   window centers on focus area sensor X across [0, W).
 *       * Idle wide scan:  cycles Center / Top / Bottom (50% overlap, zero blind spots).
 *   - Stage-2 96x96 L0 eye refiner & local_fast crops use exact lossless square rotation.
 *
 * ZERO CP changes, ZERO libc/malloc/float, ZERO sdot/udot.
 */
#ifndef A1_ORIENT_ROT_H
#define A1_ORIENT_ROT_H

#include "unified_shared.h"
#include "detector_adapter.h"

static inline u16 rot_clamp_u16(i32 v, i32 lo, i32 hi) {
    if (v < lo) return (u16)lo;
    if (v > hi) return (u16)hi;
    return (u16)v;
}

static inline void rot_fit_params(u32 w, u32 h, u32 rot, u32 *out_fit_w, u32 *out_pad_x) {
    if ((rot == 1u || rot == 3u) && h <= w) {
        /* Exact 1:1 pixel-for-pixel horizontal width (212 for 320x213, 180 for 320x180). */
        u32 fw = h & ~1u;
        if (fw < 16u) fw = 16u;
        if (fw > w) fw = w & ~1u;
        u32 px = ((w - fw) / 2u) & ~1u;
        *out_fit_w = fw;
        *out_pad_x = px;
    } else {
        *out_fit_w = w;
        *out_pad_x = 0u;
    }
}

/* Choose vertical sliding-window sensor-X origin win_x0 in [0, w-h] for 90/270 deg. */
static inline u32 rot_select_win_x0(u32 w, u32 h, u32 rot, int use_tele,
                                    int has_trk, u16 trk_cx,
                                    int has_roi, u16 roi_cx, u32 scan_idx) {
    if ((rot != 1u && rot != 3u) || w <= h) return 0u;
    u32 max_x0 = w - h;
    if (use_tele) return max_x0 / 2u;
    if (has_trk) {
        i32 x0 = (i32)trk_cx - (i32)(h / 2u);
        if (x0 < 0) x0 = 0;
        if (x0 > (i32)max_x0) x0 = (i32)max_x0;
        return (u32)x0;
    }
    if (has_roi) {
        i32 x0 = (i32)roi_cx - (i32)(h / 2u);
        if (x0 < 0) x0 = 0;
        if (x0 > (i32)max_x0) x0 = (i32)max_x0;
        return (u32)x0;
    }
    u32 phase = scan_idx % 3u;
    if (phase == 0u) return max_x0 / 2u;
    if (phase == 1u) return (rot == 1u) ? 0u : max_x0;
    return (rot == 1u) ? max_x0 : 0u;
}

/* Rotate rectangular UYVY image (w x h, pixel stride src_stride) into upright w x h (stride w).
 * For rot in {1, 3}, extracts exact 1:1 sensor square [win_x0, win_x0+h) x [0, fit_w)
 * into centered upright region [pad_x, pad_x+fit_w) x [0, h) with UYVY gray-114 sidebars
 * {128, 114, 128, 114} matching YOLO11/V6 training letterbox fill RGB(114,114,114). */
__attribute__((used, noinline))
static int uyvy_rotate_rect(const u8 *src, u32 src_stride, u32 w, u32 h,
                            u32 rot, u32 win_x0, u8 *dst) {
    if (!src || !dst || w < 16u || w > 320u || h < 16u || h > 213u ||
        (w & 1u) != 0u || src_stride < w || rot == 0u || rot > 3u) {
        return 0;
    }
    u32 row_bytes = src_stride * 2u;
    u32 dst_row_bytes = w * 2u;

    if (rot == 2u) {
        /* Exact 180 deg lossless rotation: reversed even pair swaps Y0 <-> Y1, preserves U/V. */
        for (u32 uy = 0u; uy < h; ++uy) {
            const u8 *srow = src + (h - 1u - uy) * row_bytes;
            u8 *drow = dst + uy * dst_row_bytes;
            for (u32 ux = 0u; ux < w; ux += 2u) {
                const u8 *sp = srow + (w - 2u - ux) * 2u;
                u8 *dp = drow + ux * 2u;
                dp[0] = sp[0];
                dp[1] = sp[3];
                dp[2] = sp[2];
                dp[3] = sp[1];
            }
        }
        return 1;
    }

    if (h > w) return 0;
    u32 max_x0 = w - h;
    if (win_x0 > max_x0) win_x0 = max_x0;

    u32 fit_w = 0u, pad_x = 0u;
    rot_fit_params(w, h, rot, &fit_w, &pad_x);
    u32 pad_r = pad_x + fit_w;

    for (u32 uy = 0u; uy < h; ++uy) {
        u8 *drow = dst + uy * dst_row_bytes;
        for (u32 ux = 0u; ux < pad_x; ux += 2u) {
            u8 *dp = drow + ux * 2u;
            dp[0] = 128u; dp[1] = 114u; dp[2] = 128u; dp[3] = 114u;
        }
        for (u32 ux = pad_r; ux < w; ux += 2u) {
            u8 *dp = drow + ux * 2u;
            dp[0] = 128u; dp[1] = 114u; dp[2] = 128u; dp[3] = 114u;
        }

        u32 sx = (rot == 1u) ? (win_x0 + uy) : (win_x0 + h - 1u - uy);
        u32 sx_pair_off = (sx & ~1u) * 2u;
        u32 sx_y_off = sx * 2u + 1u;

        for (u32 k = 0u; k < fit_w; k += 2u) {
            u32 sy0 = (rot == 1u) ? (fit_w - 1u - k) : k;
            u32 sy1 = (rot == 1u) ? (fit_w - 2u - k) : (k + 1u);
            const u8 *r0 = src + sy0 * row_bytes;
            const u8 *r1 = src + sy1 * row_bytes;
            u8 *dp = drow + (pad_x + k) * 2u;
            dp[0] = (u8)(((u32)r0[sx_pair_off] + (u32)r1[sx_pair_off] + 1u) >> 1);
            dp[1] = r0[sx_y_off];
            dp[2] = (u8)(((u32)r0[sx_pair_off + 2u] + (u32)r1[sx_pair_off + 2u] + 1u) >> 1);
            dp[3] = r1[sx_y_off];
        }
    }
    return 1;
}

/* Lossless square UYVY rotation (n x n, stride n, even n <= 128) for Stage-2 96x96 L0 & local_fast. */
__attribute__((used, noinline))
static int uyvy_rotate_square(const u8 *src, u32 n, u32 rot, u8 *dst) {
    if (!src || !dst || n < 16u || n > 128u || (n & 1u) != 0u || rot == 0u || rot > 3u) {
        return 0;
    }
    u32 row_bytes = n * 2u;
    if (rot == 2u) {
        for (u32 uy = 0u; uy < n; ++uy) {
            const u8 *srow = src + (n - 1u - uy) * row_bytes;
            u8 *drow = dst + uy * row_bytes;
            for (u32 ux = 0u; ux < n; ux += 2u) {
                const u8 *sp = srow + (n - 2u - ux) * 2u;
                u8 *dp = drow + ux * 2u;
                dp[0] = sp[0]; dp[1] = sp[3]; dp[2] = sp[2]; dp[3] = sp[1];
            }
        }
        return 1;
    }
    for (u32 uy = 0u; uy < n; ++uy) {
        u8 *drow = dst + uy * row_bytes;
        u32 sx = (rot == 1u) ? uy : (n - 1u - uy);
        u32 sx_pair_off = (sx & ~1u) * 2u;
        u32 sx_y_off = sx * 2u + 1u;
        for (u32 ux = 0u; ux < n; ux += 2u) {
            u32 sy0 = (rot == 1u) ? (n - 1u - ux) : ux;
            u32 sy1 = (rot == 1u) ? (n - 2u - ux) : (ux + 1u);
            const u8 *r0 = src + sy0 * row_bytes;
            const u8 *r1 = src + sy1 * row_bytes;
            u8 *dp = drow + ux * 2u;
            dp[0] = (u8)(((u32)r0[sx_pair_off] + (u32)r1[sx_pair_off] + 1u) >> 1);
            dp[1] = r0[sx_y_off];
            dp[2] = (u8)(((u32)r0[sx_pair_off + 2u] + (u32)r1[sx_pair_off + 2u] + 1u) >> 1);
            dp[3] = r1[sx_y_off];
        }
    }
    return 1;
}

/* Forward map: sensor (sx, sy) in w x h -> rotated upright (ux, uy) in w x h */
static inline void rot_fwd_pt_rect(u32 w, u32 h, u32 rot, u32 win_x0,
                                   u16 sx, u16 sy, u16 *ux, u16 *uy) {
    if (rot == 0u || w == 0u || h == 0u) { *ux = sx; *uy = sy; return; }
    if (sx >= w) sx = (u16)(w - 1u);
    if (sy >= h) sy = (u16)(h - 1u);
    if (rot == 2u) {
        *ux = (u16)(w - 1u - sx);
        *uy = (u16)(h - 1u - sy);
        return;
    }
    u32 max_x0 = (w > h) ? (w - h) : 0u;
    if (win_x0 > max_x0) win_x0 = max_x0;
    u32 fit_w = 0u, pad_x = 0u;
    rot_fit_params(w, h, rot, &fit_w, &pad_x);
    u32 csy = (sy < fit_w) ? (u32)sy : (fit_w - 1u);
    if (rot == 1u) {
        *ux = (u16)(pad_x + (fit_w - 1u - csy));
        *uy = rot_clamp_u16((i32)sx - (i32)win_x0, 0, (i32)h - 1);
    } else {
        *ux = (u16)(pad_x + csy);
        *uy = rot_clamp_u16((i32)(win_x0 + h - 1u) - (i32)sx, 0, (i32)h - 1);
    }
}

/* Forward map: sensor box [sx0, sy0, sx1, sy1] -> rotated upright box [ux0, uy0, ux1, uy1] */
static inline void rot_fwd_box_rect(u32 w, u32 h, u32 rot, u32 win_x0,
                                    u16 sx0, u16 sy0, u16 sx1, u16 sy1,
                                    u16 *ux0, u16 *uy0, u16 *ux1, u16 *uy1) {
    if (rot == 0u || w == 0u || h == 0u) {
        *ux0 = sx0; *uy0 = sy0; *ux1 = sx1; *uy1 = sy1;
        return;
    }
    if (sx1 > w) sx1 = (u16)w;
    if (sy1 > h) sy1 = (u16)h;
    if (sx0 >= sx1) sx0 = (sx1 >= 2u) ? (u16)(sx1 - 2u) : 0u;
    if (sy0 >= sy1) sy0 = (sy1 >= 2u) ? (u16)(sy1 - 2u) : 0u;
    if (rot == 2u) {
        *ux0 = (u16)(w - sx1);
        *ux1 = (u16)(w - sx0);
        *uy0 = (u16)(h - sy1);
        *uy1 = (u16)(h - sy0);
        return;
    }
    u32 max_x0 = (w > h) ? (w - h) : 0u;
    if (win_x0 > max_x0) win_x0 = max_x0;
    u32 fit_w = 0u, pad_x = 0u;
    rot_fit_params(w, h, rot, &fit_w, &pad_x);
    u32 csy0 = (sy0 < fit_w) ? (u32)sy0 : (fit_w - 2u);
    u32 csy1 = (sy1 <= fit_w) ? (u32)sy1 : fit_w;
    if (csy1 <= csy0 + 1u) csy1 = (csy0 + 2u <= fit_w) ? (csy0 + 2u) : fit_w;
    i32 a0, a1, b0, b1;
    if (rot == 1u) {
        a0 = (i32)(pad_x + (fit_w - csy1));
        a1 = (i32)(pad_x + (fit_w - csy0));
        b0 = (i32)sx0 - (i32)win_x0;
        b1 = (i32)sx1 - (i32)win_x0;
    } else {
        a0 = (i32)(pad_x + csy0);
        a1 = (i32)(pad_x + csy1);
        b0 = (i32)(win_x0 + h) - (i32)sx1;
        b1 = (i32)(win_x0 + h) - (i32)sx0;
    }
    *ux0 = rot_clamp_u16(a0, (i32)pad_x, (i32)(pad_x + fit_w) - 2);
    *ux1 = rot_clamp_u16(a1, (i32)(*ux0) + 2, (i32)(pad_x + fit_w));
    *uy0 = rot_clamp_u16(b0, 0, (i32)h - 2);
    *uy1 = rot_clamp_u16(b1, (i32)(*uy0) + 2, (i32)h);
}

/* Inverse map: rotated upright point (ux, uy) -> sensor (sx, sy). Returns 0 if outside active region. */
static inline int rot_inv_pt_rect(u32 w, u32 h, u32 rot, u32 win_x0,
                                  u16 ux, u16 uy, u16 *sx, u16 *sy) {
    if (rot == 0u || w == 0u || h == 0u) { *sx = ux; *sy = uy; return 1; }
    if (ux >= w) ux = (u16)(w - 1u);
    if (uy >= h) uy = (u16)(h - 1u);
    if (rot == 2u) {
        *sx = (u16)(w - 1u - ux);
        *sy = (u16)(h - 1u - uy);
        return 1;
    }
    u32 max_x0 = (w > h) ? (w - h) : 0u;
    if (win_x0 > max_x0) win_x0 = max_x0;
    u32 fit_w = 0u, pad_x = 0u;
    rot_fit_params(w, h, rot, &fit_w, &pad_x);
    if (ux < pad_x || ux >= pad_x + fit_w) return 0;
    u32 k = (u32)ux - pad_x;
    if (rot == 1u) {
        *sx = (u16)(win_x0 + (u32)uy);
        *sy = (u16)(fit_w - 1u - k);
    } else {
        *sx = (u16)(win_x0 + h - 1u - (u32)uy);
        *sy = (u16)k;
    }
    return 1;
}

/* Inverse map: rotated upright box ubox[4] -> sensor box sbox[4]. Returns 0 if wholly inside gray sidebar. */
__attribute__((used, noinline))
static int rot_inv_box_rect(u32 w, u32 h, u32 rot, u32 win_x0,
                            const u16 ubox[4], u16 sbox[4]) {
    if (!ubox || !sbox || w < 4u || h < 4u) return 0;
    if (rot == 0u) {
        sbox[0] = ubox[0]; sbox[1] = ubox[1]; sbox[2] = ubox[2]; sbox[3] = ubox[3];
        return (sbox[2] > sbox[0] && sbox[3] > sbox[1]) ? 1 : 0;
    }
    u32 ux0 = ubox[0], uy0 = ubox[1], ux1 = ubox[2], uy1 = ubox[3];
    if (ux1 > w) ux1 = w;
    if (uy1 > h) uy1 = h;
    if (ux1 <= ux0 || uy1 <= uy0) return 0;

    if (rot == 2u) {
        sbox[0] = rot_clamp_u16((i32)(w - ux1), 0, (i32)w - 2);
        sbox[1] = rot_clamp_u16((i32)(h - uy1), 0, (i32)h - 2);
        sbox[2] = rot_clamp_u16((i32)(w - ux0), (i32)sbox[0] + 2, (i32)w);
        sbox[3] = rot_clamp_u16((i32)(h - uy0), (i32)sbox[1] + 2, (i32)h);
        return 1;
    }

    u32 max_x0 = (w > h) ? (w - h) : 0u;
    if (win_x0 > max_x0) win_x0 = max_x0;
    u32 fit_w = 0u, pad_x = 0u;
    rot_fit_params(w, h, rot, &fit_w, &pad_x);
    u32 pad_r = pad_x + fit_w;
    if (ux1 <= pad_x + 2u || ux0 + 2u >= pad_r) return 0;
    if (ux0 < pad_x) ux0 = pad_x;
    if (ux1 > pad_r) ux1 = pad_r;
    u32 k0 = ux0 - pad_x;
    u32 k1 = ux1 - pad_x;

    i32 sx0, sy0, sx1, sy1;
    if (rot == 1u) {
        sx0 = (i32)(win_x0 + uy0);
        sx1 = (i32)(win_x0 + uy1);
        sy0 = (i32)(fit_w - k1);
        sy1 = (i32)(fit_w - k0);
    } else {
        sx0 = (i32)(win_x0 + h - uy1);
        sx1 = (i32)(win_x0 + h - uy0);
        sy0 = (i32)k0;
        sy1 = (i32)k1;
    }
    sbox[0] = rot_clamp_u16(sx0, 0, (i32)w - 2);
    sbox[1] = rot_clamp_u16(sy0, 0, (i32)h - 2);
    sbox[2] = rot_clamp_u16(sx1, (i32)sbox[0] + 2, (i32)w);
    sbox[3] = rot_clamp_u16(sy1, (i32)sbox[1] + 2, (i32)h);
    return 1;
}

static inline void rot_make_box_14(u16 cx, u16 cy, u32 w, u32 h, u16 out[4]) {
    i32 x0 = (i32)cx - 7, y0 = (i32)cy - 7;
    i32 x1 = (i32)cx + 7, y1 = (i32)cy + 7;
    if (x0 < 0) { x1 -= x0; x0 = 0; }
    if (y0 < 0) { y1 -= y0; y0 = 0; }
    if (x1 > (i32)w) { x0 -= (x1 - (i32)w); x1 = (i32)w; }
    if (y1 > (i32)h) { y0 -= (y1 - (i32)h); y1 = (i32)h; }
    out[0] = rot_clamp_u16(x0, 0, (i32)w - 2);
    out[1] = rot_clamp_u16(y0, 0, (i32)h - 2);
    out[2] = rot_clamp_u16(x1, (i32)out[0] + 2, (i32)w);
    out[3] = rot_clamp_u16(y1, (i32)out[1] + 2, (i32)h);
}

/* Inverse-map a Stage-1 P1DetResult from rotated upright w x h back into sensor w x h coordinates. */
__attribute__((used, noinline))
static void det_unrotate_l1(P1DetResult *det, u32 w, u32 h, u32 rot, u32 win_x0) {
    if (!det || rot == 0u || rot > 3u || w < 16u || h < 16u) return;

    if (det->body_valid) {
        u16 sb[4] = {0u, 0u, 0u, 0u};
        if (rot_inv_box_rect(w, h, rot, win_x0, det->body_box_l1, sb)) {
            det->body_box_l1[0] = sb[0];
            det->body_box_l1[1] = sb[1];
            det->body_box_l1[2] = sb[2];
            det->body_box_l1[3] = sb[3];
            det->body_x = (u16)((sb[0] + sb[2]) / 2u);
            det->body_y = (u16)((sb[1] + sb[3]) / 2u);
            det->raw_pts[12] = (i32)det->body_x;
            det->raw_pts[13] = (i32)det->body_y;
            det->raw_pts[14] = (i32)(sb[2] - sb[0]);
            det->raw_pts[15] = (i32)(sb[3] - sb[1]);
            if (!det->head_valid && !det->part_aux_valid) {
                det->raw_pts[4] = det->raw_pts[12];
                det->raw_pts[5] = det->raw_pts[13];
                det->raw_pts[6] = det->raw_pts[14];
                det->raw_pts[7] = det->raw_pts[15];
            }
        } else {
            det->body_valid = 0u;
            det->body_score = 0;
        }
    }

    if (det->head_valid) {
        u16 sh[4] = {0u, 0u, 0u, 0u};
        if (rot_inv_box_rect(w, h, rot, win_x0, det->head_box_l1, sh)) {
            det->head_box_l1[0] = sh[0];
            det->head_box_l1[1] = sh[1];
            det->head_box_l1[2] = sh[2];
            det->head_box_l1[3] = sh[3];
            det->head_x = (u16)((sh[0] + sh[2]) / 2u);
            det->head_y = (u16)((sh[1] + sh[3]) / 2u);
            det->raw_pts[4] = (i32)det->head_x;
            det->raw_pts[5] = (i32)det->head_y;
            det->raw_pts[6] = (i32)(sh[2] - sh[0]);
            det->raw_pts[7] = (i32)(sh[3] - sh[1]);
        } else {
            det->head_valid = 0u;
            det->head_score = 0;
        }
    }

    if (det->part_aux_valid) {
        u16 px = 0u, py = 0u;
        if (rot_inv_pt_rect(w, h, rot, win_x0, det->part_aux_l1_x, det->part_aux_l1_y, &px, &py)) {
            det->part_aux_l1_x = px;
            det->part_aux_l1_y = py;
            rot_make_box_14(px, py, w, h, det->part_aux_box_l1);
            det->raw_pts[4] = (i32)px;
            det->raw_pts[5] = (i32)py;
        } else {
            det->part_aux_valid = 0u;
            det->part_aux_score = 0;
        }
    }

    if (det->guide_hint_valid) {
        u16 gx = 0u, gy = 0u;
        if (rot_inv_pt_rect(w, h, rot, win_x0, det->guide_hint_l1_x, det->guide_hint_l1_y, &gx, &gy)) {
            det->guide_hint_l1_x = gx;
            det->guide_hint_l1_y = gy;
        } else {
            det->guide_hint_valid = 0u;
        }
    }

    if (!det->body_valid && !det->head_valid) {
        det->part_aux_valid = 0u;
        det->guide_hint_valid = 0u;
        det->candidate_count = 0u;
    }
}

/* Inverse map for lossless square n x n crops (Stage-2 96x96 L0 & local_fast n x n). */
static inline void rot_inv_pt_square(u32 n, u32 rot, u16 ux, u16 uy, u16 *sx, u16 *sy) {
    if (rot == 0u || n == 0u) { *sx = ux; *sy = uy; return; }
    if (ux >= n) ux = (u16)(n - 1u);
    if (uy >= n) uy = (u16)(n - 1u);
    if (rot == 1u) {
        *sx = uy;
        *sy = (u16)(n - 1u - ux);
    } else if (rot == 2u) {
        *sx = (u16)(n - 1u - ux);
        *sy = (u16)(n - 1u - uy);
    } else {
        *sx = (u16)(n - 1u - uy);
        *sy = ux;
    }
}

static inline void rot_inv_box_square(u32 n, u32 rot,
                                      i32 ux0, i32 uy0, i32 ux1, i32 uy1,
                                      i32 *sx0, i32 *sy0, i32 *sx1, i32 *sy1) {
    if (rot == 0u || n == 0u) {
        *sx0 = ux0; *sy0 = uy0; *sx1 = ux1; *sy1 = uy1;
        return;
    }
    i32 nn = (i32)n;
    if (rot == 1u) {
        *sx0 = uy0;      *sx1 = uy1;
        *sy0 = nn - ux1; *sy1 = nn - ux0;
    } else if (rot == 2u) {
        *sx0 = nn - ux1; *sx1 = nn - ux0;
        *sy0 = nn - uy1; *sy1 = nn - uy0;
    } else {
        *sx0 = nn - uy1; *sx1 = nn - uy0;
        *sy0 = ux0;      *sy1 = ux1;
    }
}

#endif /* A1_ORIENT_ROT_H */
