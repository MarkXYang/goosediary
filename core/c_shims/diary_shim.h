/*
 * Goose FFI bridge header for goosediary.
 * Included by `goose --include core/c_shims/diary_shim.h` after Goose emits
 * its slice (sl_u8) and builder (gs_rref / gs_bld_append) declarations.
 * Note: Goose maps `bool` to `uint8_t` in generated C.
 */

#ifndef GOOSEDIARY_SHIM_H
#define GOOSEDIARY_SHIM_H

#include <stdint.h>

typedef void (*gd_append_fn)(void *ctx, const char *data, int64_t len);

/* Pure C implementation symbols in diary_shim.c */
extern void    gd_c_last_error(gd_append_fn append, void *ctx);
extern int     gd_c_ensure_dir(const char *path, int64_t len);
extern int     gd_c_db_open(const char *path, int64_t len);
extern void    gd_c_db_close(void);
extern int64_t gd_c_entry_create(const char *t, int64_t tl, const char *b, int64_t bl,
                                 const char *m, int64_t ml, const char *tags, int64_t tagsl);
extern int     gd_c_entry_update(int64_t id, const char *t, int64_t tl, const char *b, int64_t bl,
                                 const char *m, int64_t ml, const char *tags, int64_t tagsl, int update_tags);
extern int     gd_c_entry_delete(int64_t id, int hard);
extern int     gd_c_entry_get_json(int64_t id, gd_append_fn append, void *ctx);
extern int     gd_c_entry_list_json(const char *tag, int64_t tag_len, int64_t limit,
                                    int include_deleted, gd_append_fn append, void *ctx);
extern int     gd_c_entry_search_json(const char *q, int64_t q_len, int64_t limit,
                                      gd_append_fn append, void *ctx);
extern int     gd_c_media_attach(int64_t entry_id, const char *src, int64_t src_len,
                                 const char *mdir, int64_t mdir_len, gd_append_fn append, void *ctx);
extern int     gd_c_media_list_json(int64_t entry_id, gd_append_fn append, void *ctx);
extern int     gd_c_media_get_path(int64_t att_id, const char *base, int64_t base_len,
                                   gd_append_fn append, void *ctx);
extern int     gd_c_media_delete(int64_t att_id, int hard);
extern int     gd_c_stats_json(const char *db_path, int64_t db_len, gd_append_fn append, void *ctx);
extern void    gd_c_format_time(int64_t epoch_sec, gd_append_fn append, void *ctx);
extern int     gd_c_open_with_os(const char *path, int64_t len);
extern int     gd_c_edit_in_editor(const char *init, int64_t init_len, gd_append_fn append, void *ctx);

/* Callback adapter into Goose's u8[>..] builder */
static void gd_gs_append_cb(void *ctx, const char *data, int64_t len) {
    gs_rref *out = (gs_rref *)ctx;
    if (len > 0) gs_bld_append(*out, data, len);
}

/* ---- Goose-facing extern fn wrappers ---- */
static void gd_last_error(gs_rref out) {
    gd_c_last_error(gd_gs_append_cb, &out);
}

static uint8_t gd_ensure_dir(sl_u8 path) {
    return gd_c_ensure_dir((const char *)path.data, path.len) ? 1 : 0;
}

static uint8_t gd_db_open(sl_u8 path) {
    return gd_c_db_open((const char *)path.data, path.len) ? 1 : 0;
}

static void gd_db_close(void) {
    gd_c_db_close();
}

static int64_t gd_entry_create(sl_u8 title, sl_u8 body, sl_u8 mood, sl_u8 tags_csv) {
    return gd_c_entry_create(
        (const char *)title.data, title.len,
        (const char *)body.data, body.len,
        (const char *)mood.data, mood.len,
        (const char *)tags_csv.data, tags_csv.len
    );
}

static uint8_t gd_entry_update(int64_t id, sl_u8 title, sl_u8 body, sl_u8 mood, sl_u8 tags_csv, uint8_t update_tags) {
    return gd_c_entry_update(
        id,
        (const char *)title.data, title.len,
        (const char *)body.data, body.len,
        (const char *)mood.data, mood.len,
        (const char *)tags_csv.data, tags_csv.len,
        update_tags ? 1 : 0
    ) ? 1 : 0;
}

static uint8_t gd_entry_delete(int64_t id, uint8_t hard) {
    return gd_c_entry_delete(id, hard ? 1 : 0) ? 1 : 0;
}

static uint8_t gd_entry_get_json(int64_t id, gs_rref out) {
    return gd_c_entry_get_json(id, gd_gs_append_cb, &out) ? 1 : 0;
}

static uint8_t gd_entry_list_json(sl_u8 tag_filter, int64_t limit, uint8_t include_deleted, gs_rref out) {
    return gd_c_entry_list_json((const char *)tag_filter.data, tag_filter.len, limit,
                                include_deleted ? 1 : 0, gd_gs_append_cb, &out) ? 1 : 0;
}

static uint8_t gd_entry_search_json(sl_u8 query, int64_t limit, gs_rref out) {
    return gd_c_entry_search_json((const char *)query.data, query.len, limit,
                                  gd_gs_append_cb, &out) ? 1 : 0;
}

static uint8_t gd_media_attach(int64_t entry_id, sl_u8 src_path, sl_u8 media_dir, gs_rref out) {
    return gd_c_media_attach(entry_id,
                             (const char *)src_path.data, src_path.len,
                             (const char *)media_dir.data, media_dir.len,
                             gd_gs_append_cb, &out) ? 1 : 0;
}

static uint8_t gd_media_list_json(int64_t entry_id, gs_rref out) {
    return gd_c_media_list_json(entry_id, gd_gs_append_cb, &out) ? 1 : 0;
}

static uint8_t gd_media_get_path(int64_t att_id, sl_u8 base_dir, gs_rref out) {
    return gd_c_media_get_path(att_id, (const char *)base_dir.data, base_dir.len,
                               gd_gs_append_cb, &out) ? 1 : 0;
}

static uint8_t gd_media_delete(int64_t att_id, uint8_t hard) {
    return gd_c_media_delete(att_id, hard ? 1 : 0) ? 1 : 0;
}

static uint8_t gd_stats_json(sl_u8 db_path, gs_rref out) {
    return gd_c_stats_json((const char *)db_path.data, db_path.len, gd_gs_append_cb, &out) ? 1 : 0;
}

static void gd_format_time(int64_t epoch_sec, gs_rref out) {
    gd_c_format_time(epoch_sec, gd_gs_append_cb, &out);
}

static uint8_t gd_open_with_os(sl_u8 path) {
    return gd_c_open_with_os((const char *)path.data, path.len) ? 1 : 0;
}

static uint8_t gd_edit_in_editor(sl_u8 initial, gs_rref out) {
    return gd_c_edit_in_editor((const char *)initial.data, initial.len, gd_gs_append_cb, &out) ? 1 : 0;
}

#endif /* GOOSEDIARY_SHIM_H */
