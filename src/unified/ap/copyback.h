/* Keep Ext on Format: after the card is formatted in the camera, write the plugin, its
 * settings and the AI models back from memory. Adds missing files only. */
#ifndef A1_COPYBACK_H
#define A1_COPYBACK_H

#include <stddef.h>
#include <stdint.h>

#define CB_SMALL_MAX      4096u             /* settings, markers and the .SHA file */
#define CB_PLUGIN_MAX     (1024u * 1024u)   /* limit in a1_card_loader.c */
#define CB_CHUNK          (64u * 1024u)
#define CB_RESERVE_KIB    (64u * 1024u)
#define CB_POLL_MS        100u
#define CB_CHECK_MS       1000u
#define CB_REMOVED_MS     3000u             /* longer without the card counts as a swap */
#define CB_READ_FLAG      1u
#define CB_WRITE_FLAG     0x0Eu             /* create or truncate, as the settings writers use */
#define CB_NOT_FOUND      ((int32_t)0x80000051u)
#define CB_ENABLE_FILE    "A1KEEP.ON"
enum { CB_NO_MEMORY = 1, CB_NO_PLUGIN = 2, CB_NO_SAVE_ON = 3, CB_NO_SAVE_OFF = 4 };
#define CB_TEMP_FILE      "A1KEEP.TMP"
#define CB_MODEL_DIR      "A1MODELS"
#define CB_MODEL_TEMP     CB_MODEL_DIR "/" CB_TEMP_FILE

/* AI models, saved in groups: Bird, Animal, Human, General, Insect, Plane, Car. When memory
 * runs low the last group goes first. Saving needs more free memory than dropping does, so
 * that a group is not dropped and saved again in a loop. */
#define CB_GROUPS         7u
#define CB_GROUP_MAP      ((size_t)4u * 1024u * 1024u)  /* only the pages used take memory */
#define CB_FLOOR_KIB      (48u * 1024u)
#define CB_SAVE_KIB       (56u * 1024u)
#define CB_MODEL_WAIT_MS  15000u            /* lets the AI load its own models first */
#define CB_LOW_WAIT_MS    60000u

/* The camera, or the simulated one in tests. File calls follow the Fsys_* signatures. */
typedef struct {
    void *ctx;
    uint64_t (*now_ms)(void *ctx);                  /* must keep counting while the camera sleeps */
    void (*sleep_ms)(void *ctx, uint32_t ms);
    uint32_t (*mount_mask)(void *ctx);
    uint32_t (*slot)(void *ctx, uint32_t letter);   /* physical slot behind a letter, 0 if unknown */
    uint32_t (*slot_letter)(void *ctx, uint32_t slot); /* letter now in that slot, 0 if empty */
    int32_t (*open)(void *ctx, const char *path, void **h, uint32_t flags);
    int32_t (*read)(void *ctx, void *h, void *buf, int32_t n);
    int32_t (*write)(void *ctx, void *h, const void *buf, int32_t n);
    int32_t (*flush)(void *ctx, void *h);
    int32_t (*close)(void *ctx, void *h);
    int32_t (*remove)(void *ctx, const char *path);
    int32_t (*rename)(void *ctx, const char *path, const char *name);
    int (*quiet)(void *ctx);                        /* not shooting, recording, asleep or shutting down */
    uint32_t (*settings_rev)(void *ctx);            /* odd while a settings file is being written */
    void (*moved)(void *ctx, uint32_t from, uint32_t to); /* our card changed letter */
    uint32_t (*usable_kib)(void *ctx);
    void *(*map)(void *ctx, size_t bytes);
    void (*unmap)(void *ctx, void *p, size_t bytes);
    int32_t (*mkdir)(void *ctx, const char *path);
    void (*dropped)(void *ctx, uint32_t group);     /* a model group is no longer kept */
    void (*refresh)(void *ctx);                     /* the models are back on the card */
    uint32_t (*wanted)(void *ctx);                  /* the menu row: 1 if On */
    void (*set_switch)(void *ctx, uint32_t on);     /* makes the row show what is really the case */
    void (*refused)(void *ctx, uint32_t reason);    /* why the row was changed back, CB_NO_* */
    void (*log)(void *ctx, const char *line);
} CbOps;

/* Runs for the life of the camera session. CB_ENABLE_FILE on the card is the saved setting:
 * it exists while the row is On. Never returns. */
void cb_run(const CbOps *ops, uint32_t letter);
void cb_sha256_hex(const uint8_t *data, size_t n, char out[65]);

#endif
