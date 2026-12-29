#ifndef P1_DETECTOR_ADAPTER_H
#define P1_DETECTOR_ADAPTER_H

#include <stdint.h>
#include "p1_step3_abi.h"

/*
 * Model-agnostic detector adapter decoupling Track A-v8 (Step 3 Active AF + 60 Hz Tracker + HUD)
 * from Track B models:
 *   - Track B-v6 A1SPEC6 Single-Class Specialists (2,492,416 B, 189.36M MACs, 215 KB arena):
 *       PLANE / BIRD / CAR / INSECT (+ future hot-plug HUMAN / ANIMAL / TRAIN)
 *       with paired Stage-2 L0 96x96 local refiners (45,776 B, 12.46M MACs, 73.7 KB arena)
 *       and locked high-frequency L0 96x96 eye tracking for BIRD/HUMAN/ANIMAL!
 *   - Track B-v4 Official Full-Width YOLO11n 192x128 INT8 (A1YOLO2, 2,706,768 B, 194.54M MACs,
 *       233 KB arena) — kept resident as 0 ms ALL 6-class automatic fallback!
 *   - Fallback: Track B A1MOD2 (7 Stage-1 classes + 3 Stage-2 L0 96x96 eye refiners).
 *
 * ZERO dynamic allocation; ZERO libc/math dependencies; shared static aligned arena.
 */

#define P1_DET_FMT_NONE         0u
#define P1_DET_FMT_A1MOD1       1u
#define P1_DET_FMT_A1MOD2       2u
#define P1_DET_FMT_A1YOLO1      3u
#define P1_DET_FMT_A1YOLO2_192  4u
#define P1_DET_FMT_A1SPEC6      5u
#define P1_DET_FMT_A1SPEC6_ALL  6u

/* Available P1S3_CLS_* mask for Official COCO YOLO11n 192x128 (6 classes: Bird/Animal/Plane/Car/Train/Human; NO Insect) */
#define P1_YOLO2_AVAIL_MASK     ((1u << P1S3_CLS_BIRD) | (1u << P1S3_CLS_ANIMAL) | \
                                 (1u << P1S3_CLS_PLANE) | (1u << P1S3_CLS_CAR) | \
                                 (1u << P1S3_CLS_TRAIN) | (1u << P1S3_CLS_HUMAN)) /* 0xF6u */

/* Available P1S3_CLS_* mask for Track B-v7 Fast ~12 Hz ALL_160.BIN (6 classes: Bird/Animal/Insect/Plane/Car/Human) */
#define P1_ALL160_AVAIL_MASK    ((1u << P1S3_CLS_BIRD) | (1u << P1S3_CLS_ANIMAL) | \
                                 (1u << P1S3_CLS_INSECT) | (1u << P1S3_CLS_PLANE) | \
                                 (1u << P1S3_CLS_CAR) | (1u << P1S3_CLS_HUMAN))   /* 0xBEu */

#define P1_L0_CROP_W        96u
#define P1_L0_CROP_H        96u
#define P1_L0_CROP_BYTES    (P1_L0_CROP_W * P1_L0_CROP_H * 2u) /* 18,432 B UYVY */

/* Minimum PDAF AF box floor in L0 coordinates (640x426 / 640x360) */
#define P1_AF_MIN_BOX_W_L0  48u
#define P1_AF_MIN_BOX_H_L0  48u

typedef struct {
    uint32_t class_id;       /* P1S3_CLS_* of selected subject */
    uint32_t head_valid;
    uint32_t body_valid;
    uint32_t eye_valid;      /* Stage-2 L0 refined eye valid (BIRD/HUMAN/ANIMAL) */

    int32_t  head_score;
    int32_t  body_score;
    int32_t  eye_score;

    /* Stage-1 L1 coordinates (320 x l1_h) */
    uint16_t head_x, head_y;
    uint16_t body_x, body_y;

    /* Real bounding boxes in L1 coords [x0, y0, x1, y1] */
    uint16_t head_box_l1[4];
    uint16_t body_box_l1[4];

    /* Optional H2 (0x0074AAC4) eye-search hint */
    uint16_t guide_hint_valid;
    uint16_t guide_hint_l1_x;
    uint16_t guide_hint_l1_y;

    /* Number of candidate boxes returned (0..8) */
    uint16_t candidate_count;
    uint16_t pad_det;

    /* Stage-2 refined eye in L0 coords (640 x l0_h) */
    uint16_t eye_l0_x, eye_l0_y;
    uint16_t eye_box_l0[4];

    /* Raw diagnostic structs (2 x 8 int32: [class_id, part, score, acc, x, y, w, h]) */
    int32_t  raw_pts[16];

    /* Track A-v8: Visual auxiliary part reticle in L1 coords (cockpit/car-front/bird-head/insect-head)
     * Drawn as a compact golden-amber HUD overlay for real-time visual inspection without
     * overriding rock-solid body AF on PLANE/CAR/INSECT! Also seeds L0 96x96 eye crops for BIRD/HUMAN/ANIMAL. */
    uint32_t part_aux_valid;
    int32_t  part_aux_score;
    uint16_t part_aux_l1_x;
    uint16_t part_aux_l1_y;
    uint16_t part_aux_box_l1[4];
} P1DetResult;

typedef struct {
    uint16_t af_kind;       /* P1S3_TGT_NONE / L0_EYE / HEAD / BODY */
    uint16_t af_score;      /* normalized 0..1000 */
    uint16_t af_cx, af_cy;  /* L0 center */
    uint16_t af_x0, af_y0, af_x1, af_y1; /* L0 box */
    uint16_t guide_valid;   /* 1 if head/eye/upper-subject hint available for H2 0x0074AAC4 */
    uint16_t guide_l1_x, guide_l1_y;
} P1AfSelection;

/* Inspect magic & verify integrity (SHA-256 + schema) of Stage-1 model buffer. */
int  p1_det_init_stage1(const uint8_t *model_buf, uint32_t model_len,
                        uint32_t *out_fmt, uint32_t *out_class_id);
int  p1_det_probe_a1spec_all(const uint8_t *model_buf, uint32_t model_len);
uint32_t p1_det_get_fmt(void);
uint32_t p1_det_is_fast(void);

/* Stage-2 L0 96x96 local refiner loader (supports BOTH A1SPEC6 *_L0_V6.BIN and A1MOD2 EYE_*_V2.BIN!). */
int  p1_det_init_stage2(const uint8_t *refiner_buf, uint32_t refiner_len);
void p1_det_clear_stage2(void);
int  p1_det_has_stage2(void);
uint32_t p1_det_stage2_class(void);
uint32_t p1_det_stage2_fmt(void);
int  p1_det_class_has_eye(uint32_t p1_cls);

/* Stage-1 3T inference prepare / worker / serial / collect. */
int  p1_det_prepare_l1_ex(const uint8_t *model_buf, const uint8_t *l1_uyvy, uint32_t l1_bytes,
                          uint32_t l1_w, uint32_t l1_h, uint32_t l1_stride,
                          uint32_t p1_class_mask);
int  p1_det_prepare_l1(const uint8_t *model_buf, const uint8_t *l1_uyvy, uint32_t l1_bytes,
                       uint32_t l1_w, uint32_t l1_h, uint32_t l1_stride);
void p1_det_worker(uint32_t tid);
void p1_det_serial(void);

void p1_det_collect_l1_ex(uint32_t class_id, uint32_t l1_w, uint32_t l1_h,
                          int has_prev_track, uint32_t prev_cls, uint16_t prev_cx, uint16_t prev_cy,
                          P1DetResult *out);
void p1_det_collect_l1(uint32_t class_id, uint32_t l1_w, uint32_t l1_h, P1DetResult *out);

void p1_det_remap_l0_crop_to_l1(P1DetResult *det,
                                uint32_t ox, uint32_t oy,
                                uint32_t l0_w, uint32_t l0_h,
                                uint32_t l1_w, uint32_t l1_h);

/* Stage-2 L0 96x96 local refinement (reuses caller's 3T pool via p1_det_worker/serial!).
 * Works for BOTH A1SPEC6 *_L0_V6.BIN (BIRD/HUMAN/ANIMAL eye + part) and A1MOD2 EYE_*_V2.BIN.
 * Returns bitmask: bit 0 = eye_refined, bit 1 = part_aux_refined. */
int  p1_det_prepare_l0_crop(const uint8_t *crop_uyvy, uint32_t crop_w, uint32_t crop_h);
int  p1_det_collect_l0_crop(uint32_t crop_origin_x, uint32_t crop_origin_y,
                            uint32_t l0_w, uint32_t l0_h,
                            P1DetResult *inout_det);

/* Universal AF priority ladder:
 *   Stage-2 L0 Eye (BIRD/HUMAN/ANIMAL) > Stage-1 Head (A1MOD2) > Stage-1 Full Subject Box */
void p1_det_select_af_target(const P1DetResult *det,
                             uint32_t l1_w, uint32_t l1_h,
                             uint32_t l0_w, uint32_t l0_h,
                             P1AfSelection *out);

#endif /* P1_DETECTOR_ADAPTER_H */
