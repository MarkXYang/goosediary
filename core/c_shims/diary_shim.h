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
extern int     gd_c_entry_restore(int64_t id);
extern int     gd_c_entry_list_trash_json(int64_t limit, gd_append_fn append, void *ctx);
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

/* Phase 2 & 5: Sync, E2EE & HTTP */
extern int     gd_c_sync_set_config(const char *url, int64_t url_len, const char *tok, int64_t tok_len, int set_tok);
extern int     gd_c_sync_set_enc_key(const char *key, int64_t key_len);
extern int     gd_c_e2ee_decrypt_text(const char *enc, int64_t enc_len, const char *pass, int64_t pass_len, gd_append_fn append, void *ctx);
extern int     gd_c_sync_set_last_sync(int64_t epoch);
extern int     gd_c_sync_get_config_json(gd_append_fn append, void *ctx);
extern int     gd_c_sync_export_json(int64_t since, const char *ek, int64_t ekl, gd_append_fn append, void *ctx);
extern int     gd_c_sync_upsert_entry(const char *u, int64_t ul, const char *t, int64_t tl,
                                      const char *b, int64_t bl, const char *m, int64_t ml,
                                      const char *tags, int64_t tagsl, int64_t ca, int64_t ua,
                                      int64_t da, int is_del);
extern int     gd_c_sync_upsert_attachment(const char *u, int64_t ul, const char *eu, int64_t eul,
                                           const char *k, int64_t kl, const char *mi, int64_t mil,
                                           const char *on, int64_t onl, const char *sha, int64_t shal,
                                           const char *rel, int64_t rell, int64_t sz,
                                           const char *ck, int64_t ckl, int64_t ca, int64_t da, int is_del);
extern int64_t gd_c_http_get(const char *u, int64_t ul, const char *t, int64_t tl, gd_append_fn append, void *ctx);
extern int64_t gd_c_http_post_json(const char *u, int64_t ul, const char *t, int64_t tl,
                                   const char *b, int64_t bl, gd_append_fn append, void *ctx);
extern int64_t gd_c_http_head(const char *u, int64_t ul, const char *t, int64_t tl);
extern int64_t gd_c_http_upload_file(const char *u, int64_t ul, const char *t, int64_t tl,
                                     const char *fp, int64_t fpl, const char *ek, int64_t ekl,
                                     gd_append_fn append, void *ctx);
extern int64_t gd_c_http_download_file(const char *u, int64_t ul, const char *t, int64_t tl,
                                       const char *dp, int64_t dpl, const char *ek, int64_t ekl);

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

static uint8_t gd_entry_restore(int64_t id) {
    return gd_c_entry_restore(id) ? 1 : 0;
}

static uint8_t gd_entry_list_trash_json(int64_t limit, gs_rref out) {
    return gd_c_entry_list_trash_json(limit, gd_gs_append_cb, &out) ? 1 : 0;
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

static uint8_t gd_sync_set_config(sl_u8 url, sl_u8 token, uint8_t set_token) {
    return gd_c_sync_set_config((const char *)url.data, url.len,
                                (const char *)token.data, token.len, set_token ? 1 : 0) ? 1 : 0;
}

static uint8_t gd_sync_set_enc_key(sl_u8 key) {
    return gd_c_sync_set_enc_key((const char *)key.data, key.len) ? 1 : 0;
}

static uint8_t gd_e2ee_decrypt_str(sl_u8 enc, sl_u8 pass, gs_rref out) {
    return gd_c_e2ee_decrypt_text((const char *)enc.data, enc.len,
                                  (const char *)pass.data, pass.len, gd_gs_append_cb, &out) ? 1 : 0;
}

static uint8_t gd_sync_set_last_sync(int64_t epoch) {
    return gd_c_sync_set_last_sync(epoch) ? 1 : 0;
}

static uint8_t gd_sync_get_config_json(gs_rref out) {
    return gd_c_sync_get_config_json(gd_gs_append_cb, &out) ? 1 : 0;
}

static uint8_t gd_sync_export_json(int64_t since, sl_u8 enc_key, gs_rref out) {
    return gd_c_sync_export_json(since, (const char *)enc_key.data, enc_key.len, gd_gs_append_cb, &out) ? 1 : 0;
}

static uint8_t gd_sync_upsert_entry(
    sl_u8 uuid, sl_u8 title, sl_u8 body, sl_u8 mood, sl_u8 tags_csv,
    int64_t created_at, int64_t updated_at, int64_t deleted_at, uint8_t is_deleted
) {
    return gd_c_sync_upsert_entry(
        (const char *)uuid.data, uuid.len,
        (const char *)title.data, title.len,
        (const char *)body.data, body.len,
        (const char *)mood.data, mood.len,
        (const char *)tags_csv.data, tags_csv.len,
        created_at, updated_at, deleted_at, is_deleted ? 1 : 0
    ) ? 1 : 0;
}

static uint8_t gd_sync_upsert_attachment(
    sl_u8 uuid, sl_u8 entry_uuid, sl_u8 kind, sl_u8 mime, sl_u8 orig_name,
    sl_u8 sha256, sl_u8 storage_rel, int64_t size_bytes, sl_u8 cloud_key,
    int64_t created_at, int64_t deleted_at, uint8_t is_deleted
) {
    return gd_c_sync_upsert_attachment(
        (const char *)uuid.data, uuid.len,
        (const char *)entry_uuid.data, entry_uuid.len,
        (const char *)kind.data, kind.len,
        (const char *)mime.data, mime.len,
        (const char *)orig_name.data, orig_name.len,
        (const char *)sha256.data, sha256.len,
        (const char *)storage_rel.data, storage_rel.len,
        size_bytes,
        (const char *)cloud_key.data, cloud_key.len,
        created_at, deleted_at, is_deleted ? 1 : 0
    ) ? 1 : 0;
}

static int64_t gd_http_get(sl_u8 url, sl_u8 token, gs_rref out) {
    return gd_c_http_get((const char *)url.data, url.len, (const char *)token.data, token.len, gd_gs_append_cb, &out);
}

static int64_t gd_http_post_json(sl_u8 url, sl_u8 token, sl_u8 body, gs_rref out) {
    return gd_c_http_post_json((const char *)url.data, url.len, (const char *)token.data, token.len,
                               (const char *)body.data, body.len, gd_gs_append_cb, &out);
}

static int64_t gd_http_head(sl_u8 url, sl_u8 token) {
    return gd_c_http_head((const char *)url.data, url.len, (const char *)token.data, token.len);
}

static int64_t gd_http_upload_file(sl_u8 url, sl_u8 token, sl_u8 file_path, sl_u8 enc_key, gs_rref out) {
    return gd_c_http_upload_file((const char *)url.data, url.len, (const char *)token.data, token.len,
                                 (const char *)file_path.data, file_path.len,
                                 (const char *)enc_key.data, enc_key.len, gd_gs_append_cb, &out);
}

static int64_t gd_http_download_file(sl_u8 url, sl_u8 token, sl_u8 dst_path, sl_u8 enc_key) {
    return gd_c_http_download_file((const char *)url.data, url.len, (const char *)token.data, token.len,
                                   (const char *)dst_path.data, dst_path.len,
                                   (const char *)enc_key.data, enc_key.len);
}

#endif /* GOOSEDIARY_SHIM_H */
