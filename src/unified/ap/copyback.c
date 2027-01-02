/* See copyback.h. All camera access goes through CbOps, so the tests run this same code. */
#include "copyback.h"

/* Restore order. A1PLUGIN.SHA is last: the card loader ignores a card without it, so an
 * interrupted restore can never load a partial plugin. */
static const char *const files[] = {
    "A1FL23A.CFG", "A1FL23B.CFG", "A1EXTA.CFG", "A1EXTB.CFG", "A1EX2A.CFG", "A1EX2B.CFG",
    "A1EX3A.CFG", "A1EX3B.CFG", "A1EX4A.CFG", "A1EX4B.CFG", "A1EX5A.CFG", "A1EX5B.CFG",
    "A1AI.OFF", CB_ENABLE_FILE, "A1PLUGIN.SO", "A1PLUGIN.SHA",
};
enum { SETTINGS = 14, SWITCH = 13, SO = 14, SHA = 15, FILES = 16, LOG_LINES = 150, PATH = 48 };
typedef enum { OK, BUSY, LOST, FAILED, DIFFERS } Result;

/* Most important first. The main model is the last file of its group: the plugin only looks
 * for the helpers once it finds the main one. */
#define MODEL(name) CB_MODEL_DIR "/" name ".BIN"
#define SUBJECT(name) { name, { MODEL(name "_L0_V6"), MODEL(name "_L0_FAST7"), MODEL(name "_V6") } }
enum { GROUP_FILES = 3, MAIN = 2 };
static const struct { const char *name, *file[GROUP_FILES]; } groups[CB_GROUPS] = {
    SUBJECT("BIRD"), SUBJECT("ANIMAL"), SUBJECT("HUMAN"), { "GENERAL", { NULL, NULL, MODEL("A1YOLO2") } },
    SUBJECT("INSECT"), SUBJECT("PLANE"), SUBJECT("CAR"),
};
typedef struct {
    uint8_t *mem;               /* the group's files one after the other, NULL if not kept */
    int32_t len[GROUP_FILES];   /* -1: not on the card */
    uint32_t checked;           /* agrees with the card, as far as we know */
} Group;

typedef struct {
    const CbOps *o;
    uint8_t *small, *fresh, *plugin, *scratch; /* small: one CB_SMALL_MAX slot per file but SO */
    int32_t len[FILES];                        /* -1: not on the card */
    uint32_t letter, home, slot, rev, lines; /* home: last letter confirmed to be our card */
    uint64_t t0;
    Group group[CB_GROUPS];
    uint32_t told;              /* groups already reported as dropped */
    uint32_t give, giving;      /* next model file to write back, and whether any are due */
    uint32_t tries, reported_kib;
    uint32_t yield;             /* stop long reads as soon as the camera gets busy */
    uint64_t model_next, give_start;
} Cb;

static void say(Cb *c, const char *text, const char *name, uint64_t value) {
    char line[120];
    size_t n = 0;
    if (c->lines >= LOG_LINES) return;
    ++c->lines;
    const uint64_t numbers[2] = { c->o->now_ms(c->o->ctx) - c->t0, value };
    for (const char *s = "KEEPEXT "; *s; ++s) line[n++] = *s;
    for (int i = 0; i < 2; ++i) {
        char digits[24];
        size_t d = 0;
        uint64_t v = numbers[i];
        do { digits[d++] = (char)('0' + v % 10u); v /= 10u; } while (v);
        while (d) line[n++] = digits[--d];
        if (i) break;
        line[n++] = ' ';
        for (const char *s = text; *s && n < 60; ++s) line[n++] = *s;
        line[n++] = ' ';
        for (const char *s = name; *s && n < 90; ++s) line[n++] = *s;
        if (*name) line[n++] = ' ';
    }
    line[n] = 0;
    c->o->log(c->o->ctx, line);
}

static uint32_t ror(uint32_t v, unsigned n) { return v >> n | v << (32u - n); }
static void sha_block(uint32_t h[8], const uint8_t *p) {
    static const uint32_t k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
    uint32_t w[64], s[8];
    for (int i = 0; i < 16; ++i)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; ++i)
        w[i] = w[i - 16] + (ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3) +
               w[i - 7] + (ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10);
    for (int i = 0; i < 8; ++i) s[i] = h[i];
    for (int i = 0; i < 64; ++i) {
        uint32_t a = s[7] + (ror(s[4], 6) ^ ror(s[4], 11) ^ ror(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i];
        uint32_t b = (ror(s[0], 2) ^ ror(s[0], 13) ^ ror(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
        for (int j = 7; j; --j) s[j] = s[j - 1];
        s[4] += a;
        s[0] = a + b;
    }
    for (int i = 0; i < 8; ++i) h[i] += s[i];
}
void cb_sha256_hex(const uint8_t *data, size_t n, char out[65]) {
    uint32_t h[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    uint8_t tail[128];
    size_t at = 0, rest = n % 64u, end = rest < 56u ? 64u : 128u;
    for (; at + 64u <= n; at += 64u) sha_block(h, data + at);
    for (size_t i = 0; i < 128u; ++i) tail[i] = i < rest ? data[at + i] : i == rest ? 0x80u : 0;
    for (size_t i = 0; i < 8u; ++i) tail[end - 1u - i] = (uint8_t)((uint64_t)n * 8u >> 8u * i);
    sha_block(h, tail);
    if (end == 128u) sha_block(h, tail + 64);
    for (int i = 0; i < 64; ++i) out[i] = "0123456789abcdef"[h[i / 8] >> (28 - 4 * (i % 8)) & 15u];
    out[64] = 0;
}

static int same(const uint8_t *a, const uint8_t *b, size_t n) {
    for (size_t i = 0; i < n; ++i) if (a[i] != b[i]) return 0;
    return 1;
}
static int yielding(const Cb *c) { return c->yield && !c->o->quiet(c->o->ctx); }
static uint8_t *kept(const Cb *c, int i) { return i == SO ? c->plugin : c->small + (size_t)i * CB_SMALL_MAX; }
static void path_to(const Cb *c, const char *name, char out[PATH]) {
    size_t n = 3;
    out[0] = (char)c->letter;
    out[1] = ':';
    out[2] = '/';
    while (*name && n < PATH - 1) out[n++] = *name++;
    out[n] = 0;
}
/* The letter our card moved to, or 0. Each mount takes the next letter, so ask by slot.
 * If the slot could not be identified, accept the only new letter. */
static uint32_t moved_to(const Cb *c, uint32_t mask, uint32_t others) {
    uint32_t letter = 0;
    if (c->slot) {
        letter = mask ? c->o->slot_letter(c->o->ctx, c->slot) : 0;
        return letter >= 'A' && letter <= 'Z' && (mask >> (letter - 'A') & 1u) ? letter : 0;
    }
    for (uint32_t l = 0; l < 26u; ++l)
        if ((mask & ~others) == 1u << l) letter = 'A' + l;
    return letter;
}
static void settle(Cb *c) {
    if (c->letter != c->home) c->o->moved(c->o->ctx, c->home, c->letter);
    c->home = c->letter;
}
static int present(const Cb *c) { return (c->o->mount_mask(c->o->ctx) >> (c->letter - 'A') & 1u) != 0; }
static Result ready(const Cb *c) { return !present(c) ? LOST : c->o->quiet(c->o->ctx) ? OK : BUSY; }

/* Reads a whole file into buf. Returns its length, -1 if it does not exist, -2 on any error. */
static int32_t load(const Cb *c, const char *name, uint8_t *buf, uint32_t cap) {
    char path[PATH];
    void *h = NULL;
    uint32_t at = 0;
    int32_t n;
    path_to(c, name, path);
    int32_t rc = c->o->open(c->o->ctx, path, &h, CB_READ_FLAG);
    if (rc == CB_NOT_FOUND) return -1;
    if (rc || !h) return -2;
    while ((n = c->o->read(c->o->ctx, h, buf + at, (int32_t)(cap - at < CB_CHUNK ? cap - at : CB_CHUNK))) > 0) {
        at += (uint32_t)n;
        if (at >= cap || yielding(c)) { n = -1; break; }
    }
    if (c->o->close(c->o->ctx, h) || n < 0) return -2;
    return (int32_t)at;
}
/* 1 if the file holds exactly these bytes, 0 if it differs, -1 if missing, -2 on any error. */
static int matches(const Cb *c, const char *name, const uint8_t *want, int32_t len) {
    char path[PATH];
    void *h = NULL;
    int32_t at = 0, n;
    int equal = 1;
    path_to(c, name, path);
    int32_t rc = c->o->open(c->o->ctx, path, &h, CB_READ_FLAG);
    if (rc == CB_NOT_FOUND) return -1;
    if (rc || !h) return -2;
    while ((n = c->o->read(c->o->ctx, h, c->scratch, (int32_t)CB_CHUNK)) > 0) {
        if (n > len - at || !same(c->scratch, want + at, (size_t)n)) { equal = 0; break; }
        at += n;
        if (yielding(c)) { n = -1; break; }
    }
    if (c->o->close(c->o->ctx, h) || n < 0) return -2;
    return equal && at == len;
}

/* 1 if the file exists, 0 if not, -1 if that cannot be told. Needs no buffer. */
static int exists(const Cb *c, const char *name) {
    char path[PATH];
    void *h = NULL;
    path_to(c, name, path);
    int32_t rc = c->o->open(c->o->ctx, path, &h, CB_READ_FLAG);
    if (rc == CB_NOT_FOUND) return 0;
    if (rc || !h) return -1;
    (void)c->o->close(c->o->ctx, h);
    return 1;
}

/* Copies the settings files. Keeps the previous copy unless every read succeeds undisturbed. */
static int save_settings(Cb *c) {
    int32_t len[SETTINGS];
    const uint32_t rev = c->o->settings_rev(c->o->ctx);
    if (rev & 1u) return 0;
    for (int i = 0; i < SETTINGS; ++i) {
        len[i] = load(c, files[i], c->fresh + (size_t)i * CB_SMALL_MAX, CB_SMALL_MAX);
        if (len[i] == -2) return 0;
    }
    /* A format in the middle makes the later files look missing. */
    if (!present(c) || matches(c, files[SHA], kept(c, SHA), c->len[SHA]) != 1 || c->o->settings_rev(c->o->ctx) != rev) return 0;
    for (int i = 0; i < SETTINGS; ++i) {
        uint8_t *to = kept(c, i);
        const uint8_t *from = c->fresh + (size_t)i * CB_SMALL_MAX;
        for (int32_t k = 0; k < len[i]; ++k) to[k] = from[k];
        c->len[i] = len[i];
    }
    c->rev = rev;
    return 1;
}
static int save_all(Cb *c) {
    char hex[65];
    c->len[SO] = load(c, files[SO], c->plugin, CB_PLUGIN_MAX + 1u);
    c->len[SHA] = load(c, files[SHA], kept(c, SHA), CB_SMALL_MAX);
    if (c->len[SO] <= 0 || c->len[SHA] < 64) return 0;
    cb_sha256_hex(c->plugin, (size_t)c->len[SO], hex);
    for (int i = 0; i < 64; ++i) {
        uint8_t v = kept(c, SHA)[i];
        if ((v >= 'A' && v <= 'F' ? v + 32 : v) != (uint8_t)hex[i]) return 0;
    }
    return save_settings(c);
}

static Result write_file(Cb *c, const char *name, const char *temp_name, const uint8_t *data, int32_t len) {
    const char *bare = name;
    char temp[PATH];
    void *h = NULL;
    Result r = OK;
    for (const char *s = name; *s; ++s) if (*s == '/') bare = s + 1;
    int there = matches(c, name, data, len);
    if (there == 1) return OK;
    if (there != -1) return !present(c) ? LOST : there ? FAILED : DIFFERS; /* never overwrite */
    path_to(c, temp_name, temp);
    if (c->o->open(c->o->ctx, temp, &h, CB_WRITE_FLAG) || !h) return present(c) ? FAILED : LOST;
    for (int32_t at = 0; at < len && r == OK;) {
        int32_t n = len - at < (int32_t)CB_CHUNK ? len - at : (int32_t)CB_CHUNK;
        r = ready(c);
        if (r == OK && c->o->write(c->o->ctx, h, data + at, n) != n) r = FAILED;
        at += n;
    }
    if (r == OK && c->o->flush(c->o->ctx, h)) r = FAILED;
    if (c->o->close(c->o->ctx, h) && r == OK) r = FAILED;
    if (r == OK) r = ready(c);
    if (r == OK && matches(c, temp_name, data, len) != 1) r = FAILED;
    if (r == OK && c->o->rename(c->o->ctx, temp, bare)) r = FAILED;
    if (!present(c)) return LOST;
    if (r != OK) (void)c->o->remove(c->o->ctx, temp);
    return r;
}
static Result restore(Cb *c, const char **at) {
    for (int i = 0; i < FILES; ++i) {
        if (c->len[i] < 0) continue;
        *at = files[i];
        Result r = ready(c);
        if (r == OK) r = write_file(c, files[i], CB_TEMP_FILE, kept(c, i), c->len[i]);
        if (r != OK) return r;
    }
    return OK;
}

/* True if the card still holds our plugin, so nothing just read was cut short by a format. */
static int still_ours(const Cb *c) { return present(c) && matches(c, files[SHA], kept(c, SHA), c->len[SHA]) == 1; }
static void forget(Cb *c, Group *g) {
    if (g->mem) c->o->unmap(c->o->ctx, g->mem, CB_GROUP_MAP);
    g->mem = NULL;
}
static void tell(Cb *c, uint32_t i, uint32_t kib) {
    if (c->told >> i & 1u) return;
    c->told |= 1u << i;
    say(c, "MODEL NOT KEPT", groups[i].name, kib);
    c->o->dropped(c->o->ctx, i);
}
/* Gives memory back to the camera, least important group first. Safe at any moment. */
static void drop_if_low(Cb *c, uint64_t now) {
    for (uint32_t i = CB_GROUPS; i--;) {
        Group *g = &c->group[i];
        if (!g->mem) continue;
        uint32_t kib = c->o->usable_kib(c->o->ctx);
        if (kib >= CB_FLOOR_KIB) return;
        forget(c, g);
        g->checked = 0;
        c->model_next = now + CB_LOW_WAIT_MS;
        tell(c, i, kib);
    }
}
/* Brings one group in line with the card. OK once done, LOST to start over, FAILED on a read
 * error, BUSY if there is too little memory. */
static Result save_group(Cb *c, uint32_t i) {
    Group *g = &c->group[i];
    uint8_t *at = g->mem;
    int changed = !g->mem, any = 0;
    for (int f = 0; f < GROUP_FILES; ++f) {
        if (!groups[i].file[f]) continue;
        int there = matches(c, groups[i].file[f], at, g->mem ? g->len[f] : -1);
        if (there == -2) return FAILED;
        if (there != -1) any = 1;
        if (g->mem && there != 1 && (there == 0 || g->len[f] >= 0)) changed = 1;
        if (g->mem && g->len[f] > 0) at += g->len[f];
    }
    if (!still_ours(c)) return LOST;
    if (!changed) return OK;
    forget(c, g);
    if (!any) return OK;
    uint32_t kib = c->o->usable_kib(c->o->ctx);
    uint8_t *m = kib >= CB_SAVE_KIB ? c->o->map(c->o->ctx, CB_GROUP_MAP) : NULL;
    if (!m) { tell(c, i, kib); return BUSY; }
    size_t used = 0;
    Result r = OK;
    for (int f = 0; f < GROUP_FILES && r == OK; ++f) {
        g->len[f] = -1;
        if (!groups[i].file[f]) continue;
        g->len[f] = load(c, groups[i].file[f], m + used, (uint32_t)(CB_GROUP_MAP - used));
        if (g->len[f] == -2) r = FAILED;
        else if (g->len[f] > 0) used += (size_t)g->len[f];
    }
    if (r == OK && !still_ours(c)) r = LOST;
    g->mem = m;
    if (r != OK) forget(c, g);
    else c->told &= ~(1u << i);
    return r;
}
static void save_models(Cb *c, uint64_t now) {
    uint32_t i = 0;
    while (i < CB_GROUPS && c->group[i].checked) ++i;
    if (i == CB_GROUPS) {
        uint64_t total = 0;
        for (i = 0; i < CB_GROUPS; ++i)
            for (int f = 0; f < GROUP_FILES; ++f)
                if (c->group[i].mem && c->group[i].len[f] > 0) total += (uint64_t)c->group[i].len[f];
        if (c->reported_kib != (uint32_t)(total / 1024u)) say(c, "MODELS kept kB", "", total / 1024u);
        c->reported_kib = (uint32_t)(total / 1024u);
        c->model_next = ~0ull; /* until something changes */
        return;
    }
    Result r = save_group(c, i);
    if (r == OK) { c->group[i].checked = 1; c->tries = 0; return; }
    c->model_next = now + CB_CHECK_MS;
    if (r == BUSY) {
        /* The rest would not fit either. Say so for those that are on the card. */
        for (uint32_t k = i + 1u; k < CB_GROUPS; ++k)
            if (!c->group[k].mem && exists(c, groups[k].file[MAIN]) == 1) tell(c, k, c->o->usable_kib(c->o->ctx));
        c->model_next = now + CB_LOW_WAIT_MS;
    } else if (r == FAILED && ready(c) == OK && ++c->tries == 5u) {
        say(c, "MODEL UNREADABLE", groups[i].name, 0);
        forget(c, &c->group[i]);
        c->group[i].checked = 1;
        c->tries = 0;
    }
}
/* Writes back one model file per call. */
static void give_back(Cb *c, uint64_t now) {
    const Group *g = NULL;
    uint32_t f = 0;
    for (; c->give < CB_GROUPS * GROUP_FILES; ++c->give) {
        g = &c->group[c->give / GROUP_FILES];
        f = c->give % GROUP_FILES;
        if (g->mem && g->len[f] >= 0) break;
    }
    if (c->give == CB_GROUPS * GROUP_FILES) {
        c->giving = 0;
        say(c, "MODELS RESTORED ms", "", now - c->give_start);
        c->o->refresh(c->o->ctx);
        return;
    }
    const char *name = groups[c->give / GROUP_FILES].file[f];
    const uint8_t *data = g->mem;
    for (uint32_t k = 0; k < f; ++k) if (g->len[k] > 0) data += g->len[k];
    Result r = still_ours(c) ? ready(c) : LOST;
    if (r == OK) {
        char path[PATH];
        path_to(c, CB_MODEL_DIR, path);
        (void)c->o->mkdir(c->o->ctx, path); /* fails if it exists; the write below decides */
        r = write_file(c, name, CB_MODEL_TEMP, data, g->len[f]);
    }
    if (r == FAILED && ready(c) != OK) r = BUSY; /* a shot cut the read-back short */
    if (r == DIFFERS) say(c, "MODEL LEFT AS IT IS", name, 0);
    if (r == OK || r == DIFFERS) { ++c->give; c->tries = 0; return; }
    c->model_next = now + CB_CHECK_MS;
    if (r == FAILED && ++c->tries == 3u) {
        say(c, "MODELS STOPPED at", name, 0);
        c->giving = c->tries = 0;
        c->o->refresh(c->o->ctx);
    }
}

static int wanted(const Cb *c) { return c->o->wanted(c->o->ctx) != 0; }
static void pause_ms(const Cb *c, uint32_t ms) { c->o->sleep_ms(c->o->ctx, ms); }

/* Switched on in the menu: finds the card with the plugin, whatever its letter is by now. */
static int find_plugin(Cb *c) {
    const uint32_t mask = c->o->mount_mask(c->o->ctx), was = c->letter;
    const uint32_t first = c->slot ? c->o->slot_letter(c->o->ctx, c->slot) : was;
    for (uint32_t i = 0; i <= 26u; ++i) {
        const uint32_t l = i ? 'A' + i - 1u : first;
        if (l < 'A' || l > 'Z' || !(mask >> (l - 'A') & 1u)) continue;
        c->letter = l;
        if (exists(c, files[SHA]) == 1) return 1;
    }
    c->letter = was;
    return 0;
}
/* Copies the plugin and its settings into memory. Returns 0, or why it could not. */
static uint32_t copy_card(Cb *c, int from_menu) {
    for (int tries = 0; wanted(c); pause_ms(c, CB_CHECK_MS)) {
        if (!c->o->quiet(c->o->ctx) || (c->o->settings_rev(c->o->ctx) & 1u)) continue;
        if ((!from_menu || find_plugin(c)) && present(c) && save_all(c)) return 0;
        if (++tries == 5 || !present(c)) return CB_NO_PLUGIN;
    }
    return 0;
}
static uint32_t save_on(Cb *c) {
    for (int tries = 0; wanted(c); pause_ms(c, CB_CHECK_MS)) {
        Result r = ready(c);
        if (r == BUSY) continue;
        if (r == OK) r = write_file(c, CB_ENABLE_FILE, CB_TEMP_FILE, kept(c, SWITCH), 0);
        if (r == OK || r == DIFFERS) { if (c->len[SWITCH] < 0) c->len[SWITCH] = 0; return 0; }
        if (r == LOST || ++tries == 3) return CB_NO_SAVE_ON;
    }
    return 0;
}
static void refuse(Cb *c, uint32_t why, uint32_t on) {
    say(c, "NOT READY reason", "", why);
    c->o->set_switch(c->o->ctx, on);
    c->o->refused(c->o->ctx, why);
}

static void watch(Cb *c);

void cb_run(const CbOps *o, uint32_t letter) {
    Cb cb, *c = &cb;
    c->o = o;
    c->letter = c->home = letter;
    c->lines = 0;
    c->t0 = o->now_ms(o->ctx);
    c->told = c->yield = 0;
    for (uint32_t i = 0; i < CB_GROUPS; ++i) c->group[i].mem = NULL;

    while (ready(c) == BUSY) pause_ms(c, CB_POLL_MS);
    c->slot = o->slot(o->ctx, c->letter);
    const int saved = exists(c, CB_ENABLE_FILE) == 1;
    o->set_switch(o->ctx, saved ? 1u : 0u);
    if (!saved) say(c, "OFF no", CB_ENABLE_FILE, 0);

    for (int from_menu = !saved;; from_menu = 1) {
        while (!wanted(c)) pause_ms(c, CB_POLL_MS);
        if (from_menu) say(c, "SWITCHED ON", "", 0);
        const size_t slots = (size_t)FILES * CB_SMALL_MAX;
        const size_t bytes = 2u * slots + CB_PLUGIN_MAX + 1u + CB_CHUNK;
        const uint32_t usable = o->usable_kib(o->ctx);
        uint8_t *m = usable >= CB_RESERVE_KIB + bytes / 1024u ? o->map(o->ctx, bytes) : NULL;
        if (!m) { say(c, "MEMORY free kB", "", usable); refuse(c, CB_NO_MEMORY, 0); continue; }
        c->small = m;
        c->fresh = m + slots;
        c->scratch = m + 2u * slots;
        c->plugin = c->scratch + CB_CHUNK;
        c->give = c->giving = c->tries = c->reported_kib = 0;
        for (uint32_t i = 0; i < CB_GROUPS; ++i) c->group[i].checked = 0;

        uint32_t why = copy_card(c, from_menu);
        if (!why && from_menu) why = save_on(c);
        if (why) {
            refuse(c, why, 0);
        } else {
            c->slot = o->slot(o->ctx, c->letter);
            settle(c);
            say(c, "READY plugin bytes", "", (uint64_t)c->len[SO]);
            watch(c);
            say(c, "SWITCHED OFF", "", 0);
        }
        for (uint32_t i = 0; i < CB_GROUPS; ++i) forget(c, &c->group[i]);
        o->unmap(o->ctx, m, bytes);
    }
}

/* Returns once the row is Off and CB_ENABLE_FILE has gone from our card. */
static void watch(Cb *c) {
    const CbOps *o = c->o;
    /* ours: this is the card the copy came from, and it has been in the slot ever since. */
    int ours = 1, reported = 0;
    uint32_t others = o->mount_mask(o->ctx) & ~(1u << (c->letter - 'A')), missing = 0, failures = 0;
    uint64_t seen = o->now_ms(o->ctx), next = seen, memory_next = seen;
    const uint64_t settled = seen + 120000u;
    uint32_t lowest = ~0u;
    int settled_logged = 0, off = 0, off_failures = 0;
    c->model_next = seen + CB_MODEL_WAIT_MS;
    for (;;) {
        o->sleep_ms(o->ctx, CB_POLL_MS);
        uint64_t now = o->now_ms(o->ctx);
        uint32_t mask = o->mount_mask(o->ctx), bit = 1u << (c->letter - 'A');
        int was_ours = ours;
        if (off != !wanted(c)) {
            off = !off;
            off_failures = 0;
            c->giving = 0;
            c->model_next = now;
            /* The camera gets most of the memory back at once, even with the card out. */
            for (uint32_t i = 0; i < CB_GROUPS && off; ++i) { forget(c, &c->group[i]); c->group[i].checked = 0; }
        }
        if (now >= memory_next) {
            uint32_t kib = o->usable_kib(o->ctx);
            memory_next = now + CB_CHECK_MS;
            if (lowest == ~0u || kib + 2048u <= lowest) {
                lowest = kib;
                say(c, "MEMORY free kB", "", kib);
            }
            if (!settled_logged && now >= settled) {
                settled_logged = 1;
                say(c, "MEMORY after 2 min kB", "", kib);
            }
        }
        drop_if_low(c, now);
        if (now - seen > CB_REMOVED_MS) ours = 0;
        if (!(mask & bit)) {
            uint32_t to = moved_to(c, mask, others);
            if (to) {
                const char name[2] = { (char)to, 0 };
                c->letter = to;
                bit = 1u << (to - 'A');
                missing = 0;
                reported = 0;
                next = now;
                say(c, "DRIVE", name, now - seen);
            } else if (!mask) {
                others = 0;
            }
        }
        if (was_ours && !ours) { failures = 0; say(c, "REMOVED after ms", "", now - seen); }
        if (!(mask & bit)) continue;
        seen = now;
        others = mask & ~bit;
        if (!o->quiet(o->ctx)) continue;
        if (now < next) {
            if (off || !ours || missing || now < c->model_next) continue;
            c->yield = 1;
            if (c->giving) give_back(c, now); else save_models(c, now);
            c->yield = 0;
            seen = o->now_ms(o->ctx);
            if (seen - now > CB_REMOVED_MS) seen = now; /* may hide a swap, as below */
            continue;
        }
        next = now + CB_CHECK_MS;

        if (off && ours) {
            char path[PATH];
            path_to(c, CB_ENABLE_FILE, path);
            if (!exists(c, CB_ENABLE_FILE)) return;
            if (!still_ours(c)) continue; /* a format may be under way */
            if (!o->remove(o->ctx, path)) return;
            if (++off_failures == 3) refuse(c, CB_NO_SAVE_OFF, 1);
            continue;
        }
        if (ours && !missing && o->settings_rev(o->ctx) != c->rev && save_settings(c)) say(c, "SETTINGS copied", "", c->rev);
        int there = matches(c, files[SHA], kept(c, SHA), c->len[SHA]);
        /* A check can wait inside Sony's code during a format. A longer wait may hide a swap. */
        seen = o->now_ms(o->ctx);
        if (seen - now > CB_REMOVED_MS) { seen = now; continue; }
        missing = there == -1 ? missing + 1u : 0;
        if (there == 1 && !ours) {
            ours = 1;
            c->slot = o->slot(o->ctx, c->letter);
            c->rev = ~0u; /* a computer may have changed the settings */
            settle(c);
            /* ...and the models. The old copies stay until they have been compared. */
            for (uint32_t i = 0; i < CB_GROUPS; ++i) c->group[i].checked = 0;
            c->tries = 0;
            c->model_next = now + (c->giving ? CB_CHECK_MS : CB_MODEL_WAIT_MS);
            say(c, "WATCHING again", "", c->slot);
        }
        if (off || missing < 3u) continue;
        if (!ours || (c->slot && o->slot_letter(o->ctx, c->slot) != c->letter)) {
            if (!reported) say(c, "LEFT ALONE not the same card", "", 0);
            reported = 1;
            continue;
        }
        const char *at = "";
        uint64_t start = o->now_ms(o->ctx);
        say(c, "RESTORING", "", 0);
        Result r = restore(c, &at);
        uint64_t done = o->now_ms(o->ctx);
        next = done + CB_CHECK_MS;
        if (r != LOST) seen = done;
        if (r == OK) {
            settle(c);
            missing = failures = 0;
            say(c, "RESTORED ms", "", done - start);
            c->giving = c->give = c->tries = 0;
            for (uint32_t i = 0; i < CB_GROUPS; ++i) if (c->group[i].mem) c->giving = 1;
            c->give_start = c->model_next = done;
        } else if (r == FAILED || r == DIFFERS) {
            say(c, "FAILED at", at, ++failures);
            if (failures == 3u) { ours = 0; failures = 0; }
        } else {
            say(c, r == BUSY ? "PAUSED at" : "CARD GONE at", at, 0);
        }
    }
}
