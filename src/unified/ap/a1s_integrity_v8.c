/*
 * Track A-v8 Specialist Package Integrity Checker (derived read-only from Codex 7.583 integrity.c).
 * Preserves 100% identical SHA-256, graph schema digest (schemas.h), LUT monotonicity,
 * quantization multiplier overflow guard, and -128 weight ban.
 * Extended cleanly to accept class_id 1..7 so future HUMAN_V6 (2), ANIMAL_V6 (3), TRAIN_V6 (7)
 * packages hot-plug from card A1MODELS/ with ZERO resident recompilation!
 */
#include "specialist.h"
typedef uint8_t  u8;
typedef int8_t   i8;
typedef uint32_t u32;
typedef int64_t  i64;
typedef uint64_t u64;
#include "schemas_160.h"
#include "schemas_all.h"

/* SHA-256. Digest slot bytes 96..127 are canonical zeros. */
static const u32 K[] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

static u32 rr(u32 x, u32 n) { return (x >> n) | (x << (32 - n)); }

static int sha_ok(const u8 *m, u32 filesize, const u8 *expected, int package) {
    u32 z[8] = {
        0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
        0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19
    };
    const u32 end = (filesize + 72u) & ~63u;
    for (u32 o = 0; o < end; o += 64u) {
        u32 w[64];
        for (u32 i = 0; i < 16u; ++i) {
            u32 v = 0u;
            for (u32 k = 0; k < 4u; ++k) {
                u32 j = o + i * 4u + k;
                u32 b = (j < filesize) ? ((package && j >= 96u && j < 128u) ? 0u : m[j])
                                       : ((j == filesize) ? 128u : 0u);
                v = v * 256u + b;
            }
            w[i] = v;
        }
        if (o + 64u == end) w[15] = filesize * 8u;
        for (u32 i = 16u; i < 64u; ++i) {
            u32 x = w[i - 15u], y = w[i - 2u];
            w[i] = w[i - 16u] + (rr(x, 7u) ^ rr(x, 18u) ^ (x >> 3)) +
                   w[i - 7u]  + (rr(y, 17u) ^ rr(y, 19u) ^ (y >> 10));
        }
        u32 a = z[0], b = z[1], c = z[2], d = z[3], e = z[4], f = z[5], g = z[6], h = z[7];
        for (u32 i = 0; i < 64u; ++i) {
            u32 t = h + (rr(e, 6u) ^ rr(e, 11u) ^ rr(e, 25u)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
            u32 u = (rr(a, 2u) ^ rr(a, 13u) ^ rr(a, 22u)) + ((a & b) ^ (b & c) ^ (c & a));
            h = g; g = f; f = e; e = d + t; d = c; c = b; b = a; a = t + u;
        }
        z[0] += a; z[1] += b; z[2] += c; z[3] += d;
        z[4] += e; z[5] += f; z[6] += g; z[7] += h;
    }
    for (u32 i = 0; i < 32u; ++i) {
        if (expected[i] != (u8)(z[i / 4u] >> (24u - (i % 4u) * 8u))) return 0;
    }
    return 1;
}

SAPI int a1s_check(const u8 *m, u32 bytes) {
    if (!m || ((u64)m & 3ull) || bytes < 256u || bytes > A1S_MODEL_CAP) return -1;
    const u32 *u = (const u32 *)m;
    const A1S_Header *h = (const A1S_Header *)m;
    if (u[0] != 0x50533141u || u[1] != 0x00364345u || h->version != 6u || h->bytes != bytes) return -2;
    if (!h->layers || h->layers > 200u || bytes < 256u + h->layers * 64u) return -3;
    if (!sha_ok(m, bytes, h->sha256, 1)) return -4;
    /* Accept class_id 0 (ALL_160 6-class Fast) and 1..7 (V6 / P4 Fast specialists) */
    if (h->class_id > 7u) return -5;
    if (h->assignment > 2u || (h->reg_max == 0u) != (h->assignment == 0u) ||
        (h->reg_max == 16u && h->assignment != 2u)) return -6;
    for (int j = 21; j < 24; ++j) if (!u[j] || u[j] > 1000u) return -7;
    for (int j = 32; j < 64; ++j) if (u[j]) return -8;
    int matched = 0;
    if (h->class_id) {
        for (u32 k = 0; k < (u32)(sizeof(approved) / sizeof(approved[0])); ++k) {
            int ok = 1;
            for (int j = 0; j < 16; ++j) if (u[2 + j] != approved[k].fields[j]) ok = 0;
            if (ok && h->reg_max == approved[k].fields[16] &&
                sha_ok(m + 256u, h->layers * 64u, approved[k].hash, 0)) {
                matched = 1;
            }
        }
    } else {
        for (u32 k = 0; k < (u32)(sizeof(all160) / sizeof(all160[0])); ++k) {
            int ok = 1;
            for (int j = 0; j < 16; ++j) if (u[2 + j] != all160[k].fields[j]) ok = 0;
            if (ok && h->reg_max == all160[k].fields[16] &&
                sha_ok(m + 256u, h->layers * 64u, all160[k].hash, 0)) {
                matched = 1;
            }
        }
    }
    if (!matched) return -9;
    const u32 *table = u + h->sigmoid / 4u;
    if (table[256] != 16384u) return -10;
    for (u32 k = 0; k < 256u; ++k) {
        if (table[k] > 1000u || table[k + 256u] > 16384u) return -10;
        if (k && (table[k] < table[k - 1u] || table[k + 256u] > table[k + 255u])) return -10;
    }
    for (u32 i = 0; i < h->layers; ++i) {
        const u32 *d = u + 64u + 16u * i;
        if (d[0] == 1u || d[0] == 2u) {
            for (u32 k = 0; k < d[5]; ++k) {
                int b = ((const int *)(m + d[11]))[k];
                u32 mul = u[d[12] / 4u + k];
                if (b < -(1 << 29) || b >= (1 << 29) || !mul || mul >= (1u << 29)) return -11;
                u64 bound = (u64)(b < 0 ? -b : b) +
                            128ull * 127ull * (u64)d[14] * (u64)d[14] * (u64)(d[0] == 2u ? 1u : d[6]);
                if (bound * (u64)mul + 8388608ull >= (1ull << 55)) return -12;
            }
            for (u32 k = d[10]; k < d[11]; ++k) if (m[k] == 128u) return -13;
        }
        if (d[0] == 4u || d[0] == 5u || d[0] == 8u) {
            for (int k = 0; k < (d[0] == 8u ? 1 : 2); ++k) {
                u32 a = u[d[12] / 4u + k];
                if (!a || a >= (1u << 27)) return -14;
            }
        }
    }
    return 0;
}
