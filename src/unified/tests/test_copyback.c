/* Host tests for copyback.c against a simulated camera. From src/unified:
 *   cc -std=c11 -D_DARWIN_C_SOURCE -Wall -Wextra -g -fsanitize=address,undefined -Iap \
 *      tests/test_copyback.c ap/copyback.c -o /tmp/test_copyback && /tmp/test_copyback
 * To save time, run "/tmp/test_copyback quick" and "/tmp/test_copyback steps" side by side. */
#include "copyback.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NEVER UINT64_MAX
#define SO_LEN 200000u

#define MODEL_MAX 150000u

typedef struct { char name[32]; uint8_t *data; size_t len; } File;
typedef struct { File f[64]; int letter, models_dir; uint32_t slot; } Card; /* letter 0..25, or -1 */
typedef struct { Card *card; File *file; size_t at; int writing, used; } Handle;
typedef struct { uint64_t at; void (*fn)(void); } Event;

static struct {
    uint64_t now, end;
    Card a, b, c;
    int next_letter;
    Handle h[8];
    Event ev[16];
    int busy, writes_while_busy, nesting;
    uint32_t rev;
    long ops, fail_at, cut_at;      /* counts every call that changes a card */
    int fail_hit, moved, maps;
    uint32_t usable;
    int slots_unknown, bad_move, mkdirs, refreshes, no_model_maps, live_models;
    void *maps_live[16];
    size_t map_size[16];
    uint32_t sw;                    /* menu row: 0 off, 1 on, 2 not known yet */
    char why[16];                   /* reasons given for not doing as asked */
    char told[32];                  /* groups reported as dropped, in order */
    void (*on_write)(void), (*on_open)(void);
    char log[65536];
} S;
static jmp_buf stop;
static uint8_t so[SO_LEN];
static char sha[66];
static int failures;

static File *find(Card *c, const char *name) {
    for (int i = 0; i < 64; ++i) if (c->f[i].name[0] && !strcmp(c->f[i].name, name)) return &c->f[i];
    return NULL;
}
static void drop(File *f) { free(f->data); memset(f, 0, sizeof *f); }
static File *put(Card *c, const char *name, const void *d, size_t n) {
    File *f = find(c, name);
    if (!f) for (f = c->f; f->name[0]; ++f) {}
    free(f->data);
    snprintf(f->name, sizeof f->name, "%s", name);
    f->data = malloc(n + 1);
    memcpy(f->data, d, n);
    f->len = n;
    return f;
}
static void wipe(Card *c) { c->models_dir = 0; for (int i = 0; i < 64; ++i) if (c->f[i].name[0]) drop(&c->f[i]); }
static int same(Card *c, const char *name, const void *d, size_t n) {
    File *f = find(c, name);
    return f && f->len == n && !memcmp(f->data, d, n);
}
static void unmount(Card *c) { c->letter = -1; for (int i = 0; i < 8; ++i) if (S.h[i].card == c) S.h[i].used = 0; }
static void mount(Card *c) { c->letter = S.next_letter++ % 26; }
static Card *at_letter(int l) {
    Card *all[] = { &S.a, &S.b, &S.c };
    for (int i = 0; i < 3; ++i) if (all[i]->letter == l) return all[i];
    return NULL;
}
static void tick(void) {
    for (int i = 0; i < 16; ++i) if (S.ev[i].fn && S.now >= S.ev[i].at) { void (*fn)(void) = S.ev[i].fn; S.ev[i].fn = NULL; fn(); }
    if (S.now >= S.end) longjmp(stop, 1);
}
/* Returns 1 if this card change must fail. A power cut ends the run instead. */
static int change(void) {
    ++S.ops;
    if (S.busy) S.writes_while_busy++;
    if (S.ops == S.cut_at) longjmp(stop, 2);
    if (S.ops == S.fail_at) { S.fail_hit = 1; return 1; }
    return 0;
}

static uint64_t o_now(void *p) { (void)p; return S.now; }
static void o_sleep(void *p, uint32_t ms) { (void)p; S.now += ms; tick(); }
static uint32_t o_mask(void *p) {
    (void)p;
    uint32_t m = 0;
    for (int l = 0; l < 26; ++l) if (at_letter(l)) m |= 1u << l;
    return m;
}
static uint32_t o_slot(void *p, uint32_t l) { (void)p; Card *c = at_letter((int)l - 'A'); return c && !S.slots_unknown ? c->slot : 0; }
static uint32_t o_slot_letter(void *p, uint32_t s) {
    (void)p;
    for (int l = 0; l < 26; ++l) if (at_letter(l) && at_letter(l)->slot == s) return (uint32_t)l + 'A';
    return 0;
}
static int32_t o_open(void *p, const char *path, void **h, uint32_t flags) {
    (void)p;
    *h = NULL;
    if (S.on_open) S.on_open();
    Card *c = at_letter(path[0] - 'A');
    if (!c) return (int32_t)0x80000031u;
    File *f = find(c, path + 3);
    if (flags == CB_WRITE_FLAG && strchr(path + 3, '/') && !c->models_dir) return (int32_t)0x80000051u;
    if (flags == CB_WRITE_FLAG) { if (change()) return -5; f = put(c, path + 3, "", 0); }
    else if (flags != CB_READ_FLAG) { printf("FAIL bad open flags\n"); exit(1); }
    if (!f) return CB_NOT_FOUND;
    for (int i = 0; i < 8; ++i) if (!S.h[i].used) { S.h[i] = (Handle){ c, f, 0, flags != CB_READ_FLAG, 1 }; *h = &S.h[i]; return 0; }
    printf("FAIL handles leaked\n");
    exit(1);
}
static int32_t o_read(void *p, void *h_, void *buf, int32_t n) {
    (void)p;
    Handle *h = h_;
    if (!h->used || h->card->letter < 0) return -1;
    size_t left = h->file->len - h->at;
    if ((size_t)n > left) n = (int32_t)left;
    memcpy(buf, h->file->data + h->at, (size_t)n);
    h->at += (size_t)n;
    return n;
}
static int32_t o_write(void *p, void *h_, const void *buf, int32_t n) {
    (void)p;
    Handle *h = h_;
    if (!h->used || h->card->letter < 0) return -1;
    if (change()) n /= 2; /* a short write, as on a full card */
    h->file->data = realloc(h->file->data, h->file->len + (size_t)n + 1);
    memcpy(h->file->data + h->file->len, buf, (size_t)n);
    h->file->len += (size_t)n;
    S.now += 5;
    if (S.on_write) S.on_write();
    tick();
    return n;
}
static int32_t o_flush(void *p, void *h) { (void)p; if (!((Handle *)h)->used) return -1; return change() ? -6 : 0; }
static int32_t o_close(void *p, void *h) { (void)p; int ok = ((Handle *)h)->used; ((Handle *)h)->used = 0; return ok ? 0 : -1; }
static int32_t o_remove(void *p, const char *path) {
    (void)p;
    if (strcmp(path + 3, CB_TEMP_FILE) && strcmp(path + 3, CB_MODEL_TEMP) && strcmp(path + 3, CB_ENABLE_FILE)) { printf("FAIL removed %s\n", path); failures++; }
    Card *c = at_letter(path[0] - 'A');
    if (!c) return -1;
    if (change()) return -7;
    File *f = find(c, path + 3);
    if (!f) return CB_NOT_FOUND;
    drop(f);
    return 0;
}
static int32_t o_rename(void *p, const char *path, const char *name) {
    (void)p;
    Card *c = at_letter(path[0] - 'A');
    File *f = c ? find(c, path + 3) : NULL;
    char to[32];
    const char *slash = strchr(path + 3, '/');
    snprintf(to, sizeof to, "%.*s%s", slash ? (int)(slash - path - 2) : 0, path + 3, name);
    if (!f || strchr(name, '/') || find(c, to)) return -8;
    if (change()) return -9;
    snprintf(f->name, sizeof f->name, "%s", to);
    return 0;
}
static int o_quiet(void *p) { (void)p; return !S.busy; }
static uint32_t o_rev(void *p) { (void)p; return S.rev; }
static void o_moved(void *p, uint32_t from, uint32_t to) { (void)p; if (from == (uint32_t)S.moved) S.moved = (int)to; else S.bad_move = 1; }
static int32_t o_mkdir(void *p, const char *path) {
    (void)p;
    Card *c = at_letter(path[0] - 'A');
    if (!c || strcmp(path + 3, "A1MODELS")) return -1;
    S.mkdirs++;
    if (c->models_dir) return -2;
    if (change()) return -3;
    c->models_dir = 1;
    return 0;
}
/* Each saved subject costs what the real one does. */
static uint32_t o_usable(void *p) { (void)p; uint32_t used = (uint32_t)S.live_models * 2674u; return S.usable > used ? S.usable - used : 0; }
static void *o_map(void *p, size_t n) {
    (void)p;
    if (n == CB_GROUP_MAP && S.no_model_maps) return NULL;
    S.maps++;
    for (int i = 0; i < 16; ++i) if (!S.maps_live[i]) {
        S.live_models += n == CB_GROUP_MAP;
        S.map_size[i] = n;
        return S.maps_live[i] = calloc(1, n);
    }
    printf("FAIL maps leaked\n");
    exit(1);
}
static void o_unmap(void *p, void *m, size_t n) {
    (void)p;
    for (int i = 0; i < 16; ++i) if (S.maps_live[i] == m) {
        if (S.map_size[i] != n) { printf("FAIL unmap size\n"); exit(1); }
        S.live_models -= n == CB_GROUP_MAP;
        free(m);
        S.maps_live[i] = NULL;
        return;
    }
    printf("FAIL unknown unmap\n");
    exit(1);
}
static void o_dropped(void *p, uint32_t group) { (void)p; size_t n = strlen(S.told); if (n < 31) S.told[n] = (char)('0' + group); }
static uint32_t o_wanted(void *p) { (void)p; return S.sw == 1u; }
static void o_set(void *p, uint32_t on) { (void)p; S.sw = on; }
static void o_refused(void *p, uint32_t why) { (void)p; size_t n = strlen(S.why); if (n < 15) S.why[n] = (char)('0' + why); }
static void o_refresh(void *p) { (void)p; S.refreshes++; }
static void o_log(void *p, const char *s) { (void)p; strlcat(S.log, s, sizeof S.log); strlcat(S.log, "\n", sizeof S.log); }

static const CbOps OPS = { NULL, o_now, o_sleep, o_mask, o_slot, o_slot_letter, o_open, o_read, o_write, o_flush, o_close,
                           o_remove, o_rename, o_quiet, o_rev, o_moved, o_usable, o_map, o_unmap,
                           o_mkdir, o_dropped, o_refresh, o_wanted, o_set, o_refused, o_log };
#define CHECK(x) do { if (!(x)) { failures++; printf("FAIL %s: %s\n", __func__, #x); } } while (0)

static void after(uint64_t at, void (*fn)(void)) { for (int i = 0; i < 16; ++i) if (!S.ev[i].fn) { S.ev[i] = (Event){ at, fn }; return; } }
static void install(Card *c) {
    put(c, "A1PLUGIN.SO", so, SO_LEN);
    put(c, "A1PLUGIN.SHA", sha, 65);
    put(c, "A1EX5A.CFG", "settings-one", 12);
    put(c, "A1FL23B.CFG", "look", 4);
    put(c, CB_ENABLE_FILE, "", 0);
}
static void reset(void) {
    wipe(&S.a); wipe(&S.b); wipe(&S.c);
    memset(&S, 0, sizeof S);
    S.end = 120000; S.usable = 200000; S.moved = 'A'; S.sw = 2;
    S.a.slot = 1; S.b.slot = 2; S.c.slot = 1;
    S.a.letter = S.b.letter = S.c.letter = -1;
    install(&S.a);
    mount(&S.a);
}
static int run(void) {
    int why = setjmp(stop);
    if (!why) cb_run(&OPS, 'A');
    for (int i = 0; i < 16; ++i) { free(S.maps_live[i]); S.maps_live[i] = NULL; }
    return why;
}
static int logged(const char *s) { return strstr(S.log, s) != NULL; }
static int restored(Card *c) {
    return same(c, "A1PLUGIN.SO", so, SO_LEN) && same(c, "A1PLUGIN.SHA", sha, 65) && same(c, "A1EX5A.CFG", "settings-one", 12) &&
           same(c, "A1FL23B.CFG", "look", 4) && same(c, CB_ENABLE_FILE, "", 0) && !find(c, CB_TEMP_FILE);
}
static int count(Card *c) { int n = 0; for (int i = 0; i < 64; ++i) n += c->f[i].name[0] != 0; return n; }

/* What a camera did in one logged format: A -> B, then C 1.4 s later. */
static void format_2(void) { unmount(&S.a); wipe(&S.a); put(&S.a, "SONYDIR", "x", 1); mount(&S.a); }
static void format_1(void) { unmount(&S.a); mount(&S.a); after(S.now + 1400, format_2); }
static void pull_a(void) { unmount(&S.a); }
static void pull_b(void) { unmount(&S.b); }
static void insert_a(void) { mount(&S.a); }
static void insert_blank(void) { mount(&S.c); }
static void insert_b(void) { mount(&S.b); }
static void go_busy(void) { S.busy = 1; }
static void go_quiet(void) { S.busy = 0; }
static void wipe_a(void) { wipe(&S.a); }

static void sha256_matches_known_values(void) {
    char out[65];
    cb_sha256_hex((const uint8_t *)"abc", 3, out);
    CHECK(!strcmp(out, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    cb_sha256_hex((const uint8_t *)"", 0, out);
    CHECK(!strcmp(out, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    cb_sha256_hex((const uint8_t *)"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, out);
    CHECK(!strcmp(out, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
}
static void off_without_the_enable_file(void) {
    reset(); drop(find(&S.a, CB_ENABLE_FILE)); after(30000, format_1);
    CHECK(run() == 1);
    CHECK(S.ops == 0 && S.maps == 0 && logged("OFF") && S.sw == 0 && !S.why[0]);
}
static void format_is_undone(void) {
    reset(); after(30000, format_1); run();
    CHECK(restored(&S.a) && find(&S.a, "SONYDIR"));
    CHECK(logged("READY") && logged("RESTORED"));
    CHECK(S.moved == 'A' + S.a.letter && !S.bad_move);
}
static void repeated_formats_are_undone(void) {
    reset(); after(30000, format_1); after(60000, format_1); after(90000, format_1); run();
    CHECK(restored(&S.a));
}
static void letters_wrap_round_after_z(void) {
    reset(); S.next_letter = 25; after(30000, format_1); run();
    CHECK(restored(&S.a));
}
static void swapped_blank_card_is_left_alone(void) {
    reset(); after(30000, pull_a); after(34000, insert_blank); run();
    CHECK(count(&S.c) == 0 && S.ops == 0);
}
static void quick_swap_in_the_other_slot_is_left_alone(void) {
    reset(); after(30000, pull_a); after(31000, insert_b); run();
    CHECK(count(&S.b) == 0 && S.ops == 0);
}
static void original_card_is_covered_again_after_return(void) {
    reset(); after(30000, pull_a); after(40000, insert_a); after(60000, format_1); run();
    CHECK(restored(&S.a));
}
static void deletion_while_out_of_the_camera_is_respected(void) {
    reset(); after(30000, pull_a); after(35000, wipe_a); after(40000, insert_a); run();
    CHECK(count(&S.a) == 0 && S.ops == 0);
}
static void other_card_is_never_touched(void) {
    reset(); put(&S.b, "PHOTO", "p", 1); mount(&S.b); after(30000, format_1); run();
    CHECK(restored(&S.a) && count(&S.b) == 1);
}
static void other_card_leaving_does_not_matter(void) {
    reset(); mount(&S.b); after(20000, pull_b); after(30000, format_1); run();
    CHECK(restored(&S.a) && count(&S.b) == 0);
}
static void different_version_is_not_replaced(void) {
    reset(); install(&S.c); put(&S.c, "A1PLUGIN.SHA", "other", 5);
    after(30000, pull_a); after(40000, insert_blank); run();
    CHECK(same(&S.c, "A1PLUGIN.SHA", "other", 5) && S.ops == 0);
}
static void existing_different_file_is_never_overwritten(void) {
    reset(); after(30000, format_1);
    /* appears between the format and the restore */
    extern void plant(void);
    after(31500, plant); run();
    CHECK(same(&S.a, "A1EX5A.CFG", "newer", 5) && !find(&S.a, "A1PLUGIN.SHA"));
    CHECK(logged("FAILED"));
}
void plant(void) { put(&S.a, "A1EX5A.CFG", "newer", 5); }
static void changed_settings_are_the_ones_restored(void) {
    extern void save_settings(void);
    reset(); after(20000, save_settings); after(30000, format_1); run();
    CHECK(same(&S.a, "A1EX5A.CFG", "settings-two", 12) && find(&S.a, "A1PLUGIN.SHA"));
}
void save_settings(void) { S.rev += 2; put(&S.a, "A1EX5A.CFG", "settings-two", 12); }
static void half_written_settings_are_not_copied(void) {
    extern void begin_save(void), end_save(void);
    reset(); after(20000, begin_save); after(23000, end_save); after(30000, format_1); run();
    CHECK(same(&S.a, "A1EX5A.CFG", "settings-two", 12));
}
void begin_save(void) { S.rev++; drop(find(&S.a, "A1EX5A.CFG")); }
void end_save(void) { put(&S.a, "A1EX5A.CFG", "settings-two", 12); S.rev++; }
static void format_during_a_settings_save_keeps_the_last_good_copy(void) {
    extern void begin_save(void);
    reset(); after(29950, begin_save); after(30000, format_1); run();
    CHECK(find(&S.a, "A1PLUGIN.SHA") && same(&S.a, "A1EX5A.CFG", "settings-one", 12));
}
static void nothing_is_written_while_shooting(void) {
    reset(); after(30000, format_1); after(31000, go_busy); after(50000, go_quiet); run();
    CHECK(restored(&S.a) && S.writes_while_busy == 0);
}
static int shots;
static void shoot_mid_write(void) { if (S.ops > 12 && !shots) { shots = 1; S.busy = 1; after(S.now + 8000, go_quiet); } }
static void shooting_during_a_restore_pauses_it(void) {
    reset(); shots = 0; S.on_write = shoot_mid_write; after(30000, format_1); run();
    /* Only the clean-up of its own temporary file may follow the first frame. */
    CHECK(shots == 1 && restored(&S.a) && S.writes_while_busy <= 1);
}
static void damaged_plugin_on_the_card_is_not_copied(void) {
    reset(); find(&S.a, "A1PLUGIN.SO")->data[5] ^= 1; after(30000, format_1);
    run();
    CHECK(S.ops == 0 && logged("NOT READY") && S.sw == 0 && !strcmp(S.why, "2"));
}
static void low_memory_turns_it_off(void) {
    reset(); S.usable = 60000;
    run();
    CHECK(S.maps == 0 && logged("NOT READY") && S.sw == 0 && !strcmp(S.why, "1"));
    CHECK(find(&S.a, CB_ENABLE_FILE)); /* tried again at the next start */
}
static void sleep_then_wake_on_the_same_card_still_works(void) {
    extern void nap(void);
    reset(); after(30000, nap); after(60000 + 20000, format_1); S.end = 200000; run();
    CHECK(restored(&S.a));
}
void nap(void) { S.now += 40000; unmount(&S.a); mount(&S.a); }
static void blank_card_swapped_in_during_sleep_is_left_alone(void) {
    extern void nap_swap(void);
    reset(); after(30000, nap_swap); run();
    CHECK(count(&S.c) == 0 && S.ops == 0);
}
void nap_swap(void) { S.now += 40000; unmount(&S.a); mount(&S.c); }
static void both_cards_change_letter_in_sleep(void) {
    extern void nap_both(void);
    reset(); mount(&S.b); after(30000, nap_both); after(80000, format_1); S.end = 200000; run();
    CHECK(restored(&S.a) && count(&S.b) == 0);
    CHECK(S.moved == 'A' + S.a.letter && !S.bad_move);
}
void nap_both(void) { S.now += 40000; unmount(&S.a); unmount(&S.b); mount(&S.b); mount(&S.a); }
static void swap_during_sleep_inside_a_file_check_is_left_alone(void) {
    extern void nap_in_open(void);
    reset(); S.on_open = nap_in_open; run();
    CHECK(S.on_open == NULL && count(&S.c) == 0 && S.ops == 0);
}
void nap_in_open(void) { if (S.now > 30000) { S.on_open = NULL; nap_swap(); } }
static void swap_during_sleep_inside_a_restore_is_left_alone(void) {
    extern void nap_in_write(void);
    reset(); S.on_write = nap_in_write; after(30000, format_1); run();
    CHECK(S.on_write == NULL && count(&S.c) == 0);
}
void nap_in_write(void) { if (S.ops > 12) { S.on_write = NULL; nap_swap(); } }
static void settings_changed_on_a_computer_are_picked_up(void) {
    extern void edit_settings(void);
    reset(); after(30000, pull_a); after(35000, edit_settings); after(40000, insert_a); after(60000, format_1); run();
    CHECK(same(&S.a, "A1EX5A.CFG", "settings-two", 12) && find(&S.a, "A1PLUGIN.SHA"));
}
void edit_settings(void) { put(&S.a, "A1EX5A.CFG", "settings-two", 12); }
static void unknown_slot_still_works_with_one_card(void) {
    reset(); S.slots_unknown = 1; after(30000, format_1); run();
    CHECK(restored(&S.a));
}
static void card_pulled_mid_restore_stops_cleanly(void) {
    extern void yank(void);
    reset(); S.on_write = yank; after(30000, format_1); run();
    CHECK(!find(&S.a, "A1PLUGIN.SHA") && !logged("RESTORED"));
}
void yank(void) { if (S.ops > 12) unmount(&S.a); }

static long restore_ops(void) { reset(); after(30000, format_1); run(); return S.ops; }
static void any_single_failure_is_recovered(void) {
    long n = restore_ops();
    CHECK(n > 20);
    for (long i = 1; i <= n; ++i) {
        reset(); S.fail_at = i; after(30000, format_1); run();
        if (!S.fail_hit || !restored(&S.a)) { failures++; printf("FAIL %s: step %ld\n%s", __func__, i, S.log); return; }
    }
}
static void power_cut_never_leaves_a_loadable_partial_plugin(void) {
    long n = restore_ops();
    for (long i = 1; i <= n; ++i) {
        reset(); S.cut_at = i; after(30000, format_1);
        if (run() != 2 || find(&S.a, "A1PLUGIN.SHA")) { failures++; printf("FAIL %s: step %ld\n", __func__, i); return; }
    }
}
static void lowest_free_memory_is_logged(void) {
    extern void use_memory(void), free_memory(void);
    reset(); after(20000, use_memory); after(25000, free_memory); S.end = 200000; run();
    CHECK(logged("MEMORY free kB 200000") && logged("MEMORY free kB 150000"));
    CHECK(logged("MEMORY after 2 min kB 190000") && S.ops == 0);
}
void use_memory(void) { S.usable = 150000; }
void free_memory(void) { S.usable = 190000; }
static void log_is_bounded(void) {
    reset(); S.end = 4000000; S.fail_at = -1;
    extern void flap(void);
    after(10000, flap); run();
    size_t lines = 0;
    for (const char *s = S.log; *s; ++s) lines += *s == '\n';
    CHECK(lines <= 200);
}
void flap(void) { unmount(&S.a); mount(&S.a); after(S.now + 1500, flap); }

/* ---- AI models ---- */
static const char *const subjects[7] = { "BIRD", "ANIMAL", "HUMAN", NULL, "INSECT", "PLANE", "CAR" }; /* NULL: general */
static uint8_t weights[MODEL_MAX + 64];
static int model(int g, int part, char name[32], size_t *len) {
    static const char *const part_name[3] = { "_L0_V6.BIN", "_L0_FAST7.BIN", "_V6.BIN" };
    static const size_t part_len[3] = { 3000, 70000, MODEL_MAX - 20 };
    if (g == 3 && part) return 0;
    if (g == 3) snprintf(name, 32, "A1MODELS/A1YOLO2.BIN");
    else snprintf(name, 32, "A1MODELS/%s%s", subjects[g], part_name[part]);
    *len = (g == 3 ? MODEL_MAX - 20 : part_len[part]) + (size_t)g;
    return 1;
}
static void put_models(Card *c) {
    char n[32]; size_t len;
    c->models_dir = 1;
    for (int g = 0; g < 7; ++g) for (int p = 0; p < 3; ++p) if (model(g, p, n, &len)) put(c, n, weights + g * 3 + p, len);
}
/* Groups with every file intact, as digits. Counts any damaged model file as a failure. */
static const char *models_on(Card *c) {
    static char out[8];
    char n[32]; size_t len;
    int at = 0;
    for (int g = 0; g < 7; ++g) {
        int whole = 1;
        for (int p = 0; p < 3; ++p) if (model(g, p, n, &len)) {
            if (!find(c, n)) whole = 0;
            else if (!same(c, n, weights + g * 3 + p, len)) { whole = 0; failures++; printf("FAIL damaged %s\n", n); }
        }
        if (whole) out[at++] = (char)('0' + g);
    }
    out[at] = 0;
    return out;
}
static void reset_models(void) { reset(); put_models(&S.a); S.end = 200000; }
#define ON(c, want) CHECK(!strcmp(models_on(c), want))
#define TOLD(want) CHECK(!strcmp(S.told, want))

static void all_models_come_back_after_a_format(void) {
    reset_models(); after(60000, format_1); run();
    CHECK(restored(&S.a) && !find(&S.a, CB_MODEL_TEMP) && S.refreshes == 1);
    ON(&S.a, "0123456"); TOLD("");
    /* The plugin must be safe before the long part starts. */
    const char *core = strstr(S.log, " RESTORED ms"), *models = strstr(S.log, "MODELS RESTORED ms");
    CHECK(core && models && core < models);
}
static void no_models_means_no_folder(void) {
    reset(); after(60000, format_1); S.end = 200000; run();
    CHECK(restored(&S.a) && !S.mkdirs && !S.refreshes);
}
static void repeated_formats_bring_models_back(void) {
    reset_models(); after(60000, format_1); after(100000, format_1); run();
    CHECK(restored(&S.a)); ON(&S.a, "0123456");
}
static void less_memory(void) { S.usable -= S.usable < 2674 ? S.usable : 2674; after(S.now + 3000, less_memory); }
static void models_are_dropped_in_order_bird_last(void) {
    /* 48 MiB plus seven subjects, then one subject's worth less every 3 s */
    reset_models(); after(60000, less_memory);
    S.usable = CB_FLOOR_KIB + 7 * 2674 + 9000; run();
    TOLD("6543210");
    CHECK(S.ops == 0 && S.live_models == 0);
}
static void squeeze(void) { S.usable = CB_FLOOR_KIB + 5 * 2674 + 10; }
static void only_as_many_models_as_needed_are_dropped(void) {
    reset_models(); after(50000, squeeze); after(60000, format_1); run();
    CHECK(restored(&S.a)); ON(&S.a, "01234"); TOLD("65");
}
static void dropping_happens_while_shooting(void) {
    reset_models(); after(50000, go_busy); after(50001, squeeze); S.end = 52000; run();
    TOLD("65");
}
static void memory_as_measured_on_the_camera_keeps_everything(void) {
    reset_models(); S.usable = 76188; after(60000, format_1); run();
    ON(&S.a, "0123456"); TOLD("");
}
static void low_memory_at_start_saves_the_most_important_first(void) {
    reset_models(); S.usable = 68000; after(60000, format_1); run();
    CHECK(restored(&S.a)); ON(&S.a, "0123"); TOLD("456");
}
static void plenty(void) { S.usable = 200000; }
static void dropped_models_are_saved_again_when_memory_returns(void) {
    reset_models(); after(40000, squeeze); after(50000, plenty); after(130000, format_1); run();
    ON(&S.a, "0123456"); TOLD("65");
}
static void missing_models_are_not_reported(void) {
    reset(); S.usable = 68000; S.end = 200000; run(); TOLD("");
}
static void model_memory_refused(void) {
    reset_models(); S.no_model_maps = 1; after(60000, format_1); run();
    CHECK(restored(&S.a)); ON(&S.a, "");
}
static void nothing_is_written_while_shooting_during_model_restore(void) {
    extern void shoot_mid_models(void);
    reset_models(); shots = 0; S.on_write = shoot_mid_models; after(60000, format_1); run();
    CHECK(shots == 1 && S.writes_while_busy <= 1); ON(&S.a, "0123456");
}
void shoot_mid_models(void) { if (S.ops > 60 && !shots) { shots = 1; S.busy = 1; after(S.now + 8000, go_quiet); } }
static void short_bursts_never_count_as_write_failures(void) {
    extern void burst_on_read_back(void);
    reset_models(); shots = 0; S.on_open = burst_on_read_back; after(60000, format_1); run();
    CHECK(shots == 9 && !logged("MODELS STOPPED")); ON(&S.a, "0123456");
}
/* Starts just as a finished temporary file is opened for checking. */
void burst_on_read_back(void) {
    File *t = find(&S.a, CB_MODEL_TEMP);
    if (!t || t->len < 60000 || S.busy || shots == 9) return;
    shots++; S.busy = 1; after(S.now + 500, go_quiet);
}
static void other_model_version_is_not_overwritten(void) {
    extern void plant_model(void);
    reset_models(); S.on_write = plant_model; after(60000, format_1); run();
    CHECK(same(&S.a, "A1MODELS/CAR_V6.BIN", "newer", 5));
    drop(find(&S.a, "A1MODELS/CAR_V6.BIN")); ON(&S.a, "012345");
}
void plant_model(void) { if (S.a.models_dir) { S.on_write = NULL; put(&S.a, "A1MODELS/CAR_V6.BIN", "newer", 5); } }
static void format_again_during_model_restore(void) {
    extern void format_mid_models(void);
    reset_models(); S.on_write = format_mid_models; after(60000, format_1); run();
    CHECK(S.on_write == NULL && restored(&S.a)); ON(&S.a, "0123456");
}
void format_mid_models(void) { if (S.ops > 60) { S.on_write = NULL; format_1(); } }
static void removal_during_model_restore_finishes_later(void) {
    extern void unplug_mid_models(void);
    reset_models(); S.on_write = unplug_mid_models; after(60000, format_1); run();
    CHECK(S.on_write == NULL && restored(&S.a)); ON(&S.a, "0123456");
}
void unplug_mid_models(void) { if (S.ops > 60) { S.on_write = NULL; unmount(&S.a); after(S.now + 20000, insert_a); } }
static void blank_card_during_model_restore_is_left_alone(void) {
    extern void swap_mid_models(void);
    reset_models(); S.on_write = swap_mid_models; after(60000, format_1); run();
    CHECK(S.on_write == NULL && count(&S.c) == 0 && !S.c.models_dir);
}
void swap_mid_models(void) { if (S.ops > 60) { S.on_write = NULL; unmount(&S.a); after(S.now + 4000, insert_blank); } }
static void memory_runs_out_during_model_restore(void) {
    extern void squeeze_mid_models(void);
    reset_models(); S.on_write = squeeze_mid_models; after(60000, format_1); run();
    CHECK(S.on_write == NULL && restored(&S.a)); ON(&S.a, "01234"); TOLD("65");
}
void squeeze_mid_models(void) { if (S.ops > 60) { S.on_write = NULL; squeeze(); } }
static void models_changed_on_a_computer_are_picked_up(void) {
    extern void edit_models(void);
    reset_models(); after(50000, pull_a); after(55000, edit_models); after(60000, insert_a); after(100000, format_1); run();
    CHECK(!find(&S.a, "A1MODELS/CAR_V6.BIN") && same(&S.a, "A1MODELS/PLANE_V6.BIN", "new plane", 9));
}
void edit_models(void) { drop(find(&S.a, "A1MODELS/CAR_V6.BIN")); put(&S.a, "A1MODELS/PLANE_V6.BIN", "new plane", 9); }
static void waking_and_formatting_at_once_still_restores_models(void) {
    extern void nap(void);
    reset_models(); after(60000, nap); after(102500, format_1); S.end = 300000; run();
    CHECK(restored(&S.a)); ON(&S.a, "0123456");
}
static void format_while_models_are_being_read(void) {
    for (uint64_t t = 14000; t < 20000; t += 100) {
        reset_models(); after(t, format_2); run();
        if (!restored(&S.a) || find(&S.a, CB_MODEL_TEMP)) { failures++; printf("FAIL %s at %llu\n", __func__, (unsigned long long)t); return; }
        /* whatever was saved by then is a run from the top of the keep order */
        if (strncmp("0123456", models_on(&S.a), strlen(models_on(&S.a)))) { failures++; printf("FAIL %s order\n", __func__); return; }
    }
}
static void any_single_failure_while_restoring_models(void) {
    reset_models(); after(60000, format_1); run();
    const long n = S.ops;
    CHECK(n > 100);
    for (long i = 1; i <= n; ++i) {
        reset_models(); S.fail_at = i; after(60000, format_1); run();
        if (!S.fail_hit || !restored(&S.a) || find(&S.a, CB_MODEL_TEMP) || strcmp(models_on(&S.a), "0123456")) {
            failures++; printf("FAIL %s: step %ld\n%s", __func__, i, S.log); return;
        }
    }
    for (long i = 1; i <= n; ++i) { /* a power cut may leave only the temporary file incomplete */
        reset_models(); S.cut_at = i; after(60000, format_1);
        CHECK(run() == 2); (void)models_on(&S.a);
    }
}
static void full_card_gives_up_on_models(void) {
    extern void fail_models(void);
    reset_models(); S.on_open = fail_models; after(60000, format_1); run();
    CHECK(restored(&S.a) && logged("MODELS STOPPED")); ON(&S.a, "");
    CHECK(S.ops < 200);
}
void fail_models(void) { if (S.a.models_dir && S.now > 60000) S.fail_at = S.ops + 1; }

/* ---- the menu row ---- */
#define MARKED(c) (find(c, CB_ENABLE_FILE) != NULL)
static void row_on(void) { S.sw = 1; }
static void row_off(void) { S.sw = 0; }
static void reset_off(void) { reset_models(); drop(find(&S.a, CB_ENABLE_FILE)); }

static void row_shows_what_was_saved(void) {
    reset(); S.end = 5000; run(); CHECK(S.sw == 1);
    reset(); drop(find(&S.a, CB_ENABLE_FILE)); S.end = 5000; run(); CHECK(S.sw == 0);
}
static void switch_file_with_text_in_it_still_counts(void) {
    reset_models(); put(&S.a, CB_ENABLE_FILE, "yes", 3); after(60000, format_1); run();
    CHECK(S.sw == 1 && same(&S.a, CB_ENABLE_FILE, "yes", 3) && find(&S.a, "A1PLUGIN.SHA")); ON(&S.a, "0123456");
    reset_models(); put(&S.a, CB_ENABLE_FILE, "yes", 3); after(30000, row_off); run();
    CHECK(!MARKED(&S.a));
}
static void switching_on_saves_the_choice_and_works(void) {
    reset_off(); after(10000, row_on); S.end = 20000; run();
    CHECK(S.sw == 1 && MARKED(&S.a) && !S.why[0]);
    reset_off(); after(10000, row_on); after(60000, format_1); run();
    CHECK(restored(&S.a) && S.sw == 1); ON(&S.a, "0123456");
}
static void switching_off_undoes_everything(void) {
    reset_models(); after(50000, row_off); after(60000, format_1); run();
    CHECK(!MARKED(&S.a) && count(&S.a) == 1 && S.sw == 0);
    int live = 0;
    reset_models(); after(50000, row_off); S.end = 55000;
    if (!setjmp(stop)) cb_run(&OPS, 'A');
    for (int i = 0; i < 16; ++i) live += S.maps_live[i] != NULL;
    CHECK(!live && !MARKED(&S.a) && find(&S.a, "A1PLUGIN.SHA")); ON(&S.a, "0123456");
}
static void switching_off_and_on_again(void) {
    reset_models(); after(40000, row_off); after(50000, row_on); after(90000, format_1); run();
    CHECK(restored(&S.a) && S.sw == 1); ON(&S.a, "0123456");
}
static void nothing_changes_on_the_card_while_shooting(void) {
    reset_models(); after(40000, go_busy); after(40001, row_off); after(50000, go_quiet); S.end = 49000; run();
    CHECK(MARKED(&S.a) && S.ops == 0);
    reset_models(); after(40000, go_busy); after(40001, row_off); after(50000, go_quiet); run();
    CHECK(!MARKED(&S.a) && !S.writes_while_busy);
}
static void switched_off_with_the_card_out(void) {
    reset_models(); after(40000, pull_a); after(45000, row_off); after(50000, insert_blank); run();
    CHECK(MARKED(&S.a) && S.sw == 0 && count(&S.c) == 0);
    reset_models(); after(40000, pull_a); after(45000, row_off); after(60000, insert_a); run();
    CHECK(!MARKED(&S.a) && S.sw == 0);
}
static void off_and_back_on_before_the_card_returns(void) {
    reset_models(); after(40000, pull_a); after(45000, row_off); after(50000, row_on); after(60000, insert_a);
    after(100000, format_1); run();
    CHECK(restored(&S.a) && S.sw == 1); ON(&S.a, "0123456");
}
static void switching_off_in_the_middle_of_a_format(void) {
    reset_models(); after(60000, format_1); after(60700, row_off); run();
    CHECK(count(&S.a) == 1 && S.sw == 0);
}
static void switching_off_during_a_model_restore(void) {
    extern void off_mid_models(void);
    reset_models(); S.on_write = off_mid_models; after(60000, format_1); run();
    CHECK(!MARKED(&S.a) && !find(&S.a, CB_MODEL_TEMP) && find(&S.a, "A1PLUGIN.SHA") && S.sw == 0); (void)models_on(&S.a);
}
void off_mid_models(void) { if (S.ops > 60) { S.on_write = NULL; S.sw = 0; } }
static void switching_on_is_refused_without_memory(void) {
    reset_off(); S.usable = 60000; after(10000, row_on); run();
    CHECK(S.sw == 0 && !MARKED(&S.a) && !strcmp(S.why, "1") && S.ops == 0);
}
static void switching_on_is_refused_without_the_plugin(void) {
    reset_off(); after(10000, format_1); after(20000, row_on); run();
    CHECK(S.sw == 0 && count(&S.a) == 1 && !strcmp(S.why, "2") && S.ops == 0);
    reset_off(); after(10000, pull_a); after(20000, row_on); run();
    CHECK(S.sw == 0 && !strcmp(S.why, "2"));
}
static void switching_on_after_the_letter_changed(void) {
    extern void nap_both(void);
    reset_off(); mount(&S.b); after(10000, nap_both); after(60000, row_on); after(120000, format_1); S.end = 300000; run();
    CHECK(restored(&S.a) && count(&S.b) == 0 && S.moved == 'A' + S.a.letter && !S.bad_move); ON(&S.a, "0123456");
}
static void card_refuses(void) { if (S.now > 9000) S.fail_at = S.ops + 1; }
static void a_card_that_cannot_be_written_is_reported(void) {
    reset_off(); S.on_open = card_refuses; after(10000, row_on); run();
    CHECK(S.sw == 0 && !MARKED(&S.a) && !strcmp(S.why, "3"));
    reset_models(); S.on_open = card_refuses; after(30000, row_off); run();
    CHECK(S.sw == 1 && MARKED(&S.a) && !strcmp(S.why, "4"));
}
static void row_and_card_agree_after_any_failure(void) {
    for (long i = 1; i <= 8; ++i) {
        reset_off(); S.fail_at = i; after(10000, row_on); S.end = 40000; run();
        CHECK(S.sw == 1 && MARKED(&S.a) && !find(&S.a, CB_TEMP_FILE));
        reset_models(); S.fail_at = i; after(30000, row_off); S.end = 60000; run();
        CHECK(S.sw == 0 && !MARKED(&S.a));
    }
}

/* No argument: everything. "quick" or "steps": one half, so both can run at once. */
int main(int argc, char **argv) {
    const int quick = argc < 2 || !strcmp(argv[1], "quick"), steps = argc < 2 || !strcmp(argv[1], "steps");
    if (!quick && !steps) return 2;
    for (size_t i = 0; i < SO_LEN; ++i) so[i] = (uint8_t)(i * 31 + (i >> 8));
    for (size_t i = 0; i < sizeof weights; ++i) weights[i] = (uint8_t)(i * 7 + (i >> 7));
    S.a.letter = S.b.letter = S.c.letter = -1;
    cb_sha256_hex(so, SO_LEN, sha);
    sha[64] = '\n';
    if (steps) {
        any_single_failure_is_recovered();
        power_cut_never_leaves_a_loadable_partial_plugin();
        format_while_models_are_being_read();
        any_single_failure_while_restoring_models();
    }
    if (!quick) goto done;
    sha256_matches_known_values();
    off_without_the_enable_file();
    format_is_undone();
    repeated_formats_are_undone();
    letters_wrap_round_after_z();
    swapped_blank_card_is_left_alone();
    quick_swap_in_the_other_slot_is_left_alone();
    original_card_is_covered_again_after_return();
    deletion_while_out_of_the_camera_is_respected();
    other_card_is_never_touched();
    other_card_leaving_does_not_matter();
    different_version_is_not_replaced();
    existing_different_file_is_never_overwritten();
    changed_settings_are_the_ones_restored();
    half_written_settings_are_not_copied();
    format_during_a_settings_save_keeps_the_last_good_copy();
    nothing_is_written_while_shooting();
    shooting_during_a_restore_pauses_it();
    damaged_plugin_on_the_card_is_not_copied();
    low_memory_turns_it_off();
    sleep_then_wake_on_the_same_card_still_works();
    blank_card_swapped_in_during_sleep_is_left_alone();
    both_cards_change_letter_in_sleep();
    swap_during_sleep_inside_a_file_check_is_left_alone();
    swap_during_sleep_inside_a_restore_is_left_alone();
    settings_changed_on_a_computer_are_picked_up();
    unknown_slot_still_works_with_one_card();
    card_pulled_mid_restore_stops_cleanly();
    lowest_free_memory_is_logged();
    log_is_bounded();
    all_models_come_back_after_a_format();
    no_models_means_no_folder();
    repeated_formats_bring_models_back();
    models_are_dropped_in_order_bird_last();
    only_as_many_models_as_needed_are_dropped();
    dropping_happens_while_shooting();
    memory_as_measured_on_the_camera_keeps_everything();
    low_memory_at_start_saves_the_most_important_first();
    dropped_models_are_saved_again_when_memory_returns();
    missing_models_are_not_reported();
    model_memory_refused();
    nothing_is_written_while_shooting_during_model_restore();
    short_bursts_never_count_as_write_failures();
    other_model_version_is_not_overwritten();
    format_again_during_model_restore();
    removal_during_model_restore_finishes_later();
    blank_card_during_model_restore_is_left_alone();
    memory_runs_out_during_model_restore();
    models_changed_on_a_computer_are_picked_up();
    waking_and_formatting_at_once_still_restores_models();
    full_card_gives_up_on_models();
    row_shows_what_was_saved();
    switch_file_with_text_in_it_still_counts();
    switching_on_saves_the_choice_and_works();
    switching_off_undoes_everything();
    switching_off_and_on_again();
    nothing_changes_on_the_card_while_shooting();
    switched_off_with_the_card_out();
    off_and_back_on_before_the_card_returns();
    switching_off_in_the_middle_of_a_format();
    switching_off_during_a_model_restore();
    switching_on_is_refused_without_memory();
    switching_on_is_refused_without_the_plugin();
    switching_on_after_the_letter_changed();
    a_card_that_cannot_be_written_is_reported();
    row_and_card_agree_after_any_failure();
done:
    printf(failures ? "%d check(s) failed\n" : "all copy-back tests passed\n", failures);
    return failures != 0;
}
