/*
 * goosediary - C shim for SQLite3 (with FTS5), SHA-256 media hashing,
 * UUIDv4 generation, and OS helpers (viewer / $EDITOR / mkdir -p).
 *
 * Designed to be 100% pure C with zero dependency on Goose runtime internals,
 * so it can be shared across Desktop CLI, Desktop GUI, and Android NDK.
 */

#define _POSIX_C_SOURCE 200809L

#include "../../third_party/sqlite/sqlite3.h"

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef void (*gd_append_fn)(void *ctx, const char *data, int64_t len);

/* ---- Global state (single-threaded CLI / core handle) ---- */
static sqlite3 *g_db = NULL;
static char g_last_err[1024] = {0};

static void set_err(const char *msg) {
    if (!msg) {
        g_last_err[0] = '\0';
        return;
    }
    snprintf(g_last_err, sizeof(g_last_err), "%s", msg);
}

static void set_sql_err(const char *prefix) {
    const char *e = g_db ? sqlite3_errmsg(g_db) : "database not open";
    snprintf(g_last_err, sizeof(g_last_err), "%s: %s", prefix, e);
}

void gd_c_last_error(gd_append_fn append, void *ctx) {
    if (g_last_err[0] != '\0') {
        append(ctx, g_last_err, (int64_t)strlen(g_last_err));
    }
}

/* ---- Helpers: NUL-terminated copy from (ptr, len) ---- */
static char *dup_slice(const char *s, int64_t len) {
    if (len < 0) len = 0;
    char *p = (char *)malloc((size_t)len + 1);
    if (!p) return NULL;
    if (len > 0 && s) memcpy(p, s, (size_t)len);
    p[len] = '\0';
    return p;
}

/* ---- Helpers: JSON string writer into callback ---- */
static void json_put_raw(gd_append_fn append, void *ctx, const char *s) {
    append(ctx, s, (int64_t)strlen(s));
}

static void json_put_i64(gd_append_fn append, void *ctx, int64_t v) {
    char buf[32];
    int n = snprintf(buf, sizeof(buf), "%lld", (long long)v);
    append(ctx, buf, n);
}

static void json_put_str(gd_append_fn append, void *ctx, const char *s) {
    append(ctx, "\"", 1);
    if (s) {
        const unsigned char *p = (const unsigned char *)s;
        while (*p) {
            unsigned char c = *p++;
            if (c == '"') {
                append(ctx, "\\\"", 2);
            } else if (c == '\\') {
                append(ctx, "\\\\", 2);
            } else if (c == '\n') {
                append(ctx, "\\n", 2);
            } else if (c == '\r') {
                append(ctx, "\\r", 2);
            } else if (c == '\t') {
                append(ctx, "\\t", 2);
            } else if (c < 0x20) {
                char esc[8];
                int n = snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)c);
                append(ctx, esc, n);
            } else {
                append(ctx, (const char *)&c, 1);
            }
        }
    }
    append(ctx, "\"", 1);
}

/* ---- Pure C SHA-256 (FIPS 180-4) ---- */
typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t data[64];
    size_t datalen;
} sha256_ctx_t;

static const uint32_t SHA256_K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

static inline uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32 - n));
}

static void sha256_transform(sha256_ctx_t *ctx, const uint8_t data[64]) {
    uint32_t m[64];
    for (int i = 0, j = 0; i < 16; ++i, j += 4) {
        m[i] = ((uint32_t)data[j] << 24) | ((uint32_t)data[j + 1] << 16) |
               ((uint32_t)data[j + 2] << 8) | ((uint32_t)data[j + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = rotr32(m[i - 15], 7) ^ rotr32(m[i - 15], 18) ^ (m[i - 15] >> 3);
        uint32_t s1 = rotr32(m[i - 2], 17) ^ rotr32(m[i - 2], 19) ^ (m[i - 2] >> 10);
        m[i] = m[i - 16] + s0 + m[i - 7] + s1;
    }
    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + SHA256_K[i] + m[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void sha256_init(sha256_ctx_t *ctx) {
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667; ctx->state[1] = 0xbb67ae85;
    ctx->state[2] = 0x3c6ef372; ctx->state[3] = 0xa54ff53a;
    ctx->state[4] = 0x510e527f; ctx->state[5] = 0x9b05688c;
    ctx->state[6] = 0x1f83d9ab; ctx->state[7] = 0x5be0cd19;
}

static void sha256_update(sha256_ctx_t *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64) {
            sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}

static void sha256_final_hex(sha256_ctx_t *ctx, char out_hex[65]) {
    size_t i = ctx->datalen;
    ctx->bitlen += ctx->datalen * 8;
    ctx->data[i++] = 0x80;
    if (i > 56) {
        while (i < 64) ctx->data[i++] = 0x00;
        sha256_transform(ctx, ctx->data);
        i = 0;
    }
    while (i < 56) ctx->data[i++] = 0x00;
    for (int j = 7; j >= 0; --j) {
        ctx->data[56 + (7 - j)] = (uint8_t)((ctx->bitlen >> (j * 8)) & 0xff);
    }
    sha256_transform(ctx, ctx->data);

    static const char hex[] = "0123456789abcdef";
    for (int k = 0; k < 8; ++k) {
        for (int b = 3; b >= 0; --b) {
            uint8_t v = (uint8_t)((ctx->state[k] >> (b * 8)) & 0xff);
            out_hex[(k * 4 + (3 - b)) * 2]     = hex[v >> 4];
            out_hex[(k * 4 + (3 - b)) * 2 + 1] = hex[v & 0x0f];
        }
    }
    out_hex[64] = '\0';
}

/* ---- UUIDv4 ---- */
static void gen_uuid_v4(char out[37]) {
    uint8_t b[16];
    FILE *f = fopen("/dev/urandom", "rb");
    if (f && fread(b, 1, 16, f) == 16) {
        fclose(f);
    } else {
        if (f) fclose(f);
        srand((unsigned)time(NULL) ^ (unsigned)getpid());
        for (int i = 0; i < 16; ++i) b[i] = (uint8_t)(rand() & 0xff);
    }
    b[6] = (uint8_t)((b[6] & 0x0f) | 0x40);
    b[8] = (uint8_t)((b[8] & 0x3f) | 0x80);
    snprintf(out, 37,
        "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
        b[0],b[1],b[2],b[3], b[4],b[5], b[6],b[7],
        b[8],b[9], b[10],b[11],b[12],b[13],b[14],b[15]);
}

/* ---- Recursive mkdir -p ---- */
static int mkdir_p_c(const char *path) {
    if (!path || !*path) return 0;
    char tmp[1024];
    size_t len = strlen(path);
    if (len >= sizeof(tmp)) return 0;
    memcpy(tmp, path, len + 1);
    if (len > 1 && tmp[len - 1] == '/') tmp[len - 1] = '\0';

    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return 0;
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return 0;
    return 1;
}

int gd_c_ensure_dir(const char *path, int64_t len) {
    char *p = dup_slice(path, len);
    if (!p) return 0;
    int ok = mkdir_p_c(p);
    if (!ok) set_err("failed to create directory");
    free(p);
    return ok;
}

/* ---- Schema ---- */
static const char *SCHEMA_SQL =
    "PRAGMA journal_mode=WAL;"
    "PRAGMA foreign_keys=ON;"
    "CREATE TABLE IF NOT EXISTS entries ("
    "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  uuid        TEXT NOT NULL UNIQUE,"
    "  title       TEXT NOT NULL DEFAULT '',"
    "  body        TEXT NOT NULL DEFAULT '',"
    "  mood        TEXT NOT NULL DEFAULT '',"
    "  created_at  INTEGER NOT NULL,"
    "  updated_at  INTEGER NOT NULL,"
    "  deleted_at  INTEGER DEFAULT NULL"
    ");"
    "CREATE TABLE IF NOT EXISTS tags ("
    "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  name        TEXT NOT NULL UNIQUE COLLATE NOCASE"
    ");"
    "CREATE TABLE IF NOT EXISTS entry_tags ("
    "  entry_id    INTEGER NOT NULL REFERENCES entries(id) ON DELETE CASCADE,"
    "  tag_id      INTEGER NOT NULL REFERENCES tags(id) ON DELETE CASCADE,"
    "  PRIMARY KEY (entry_id, tag_id)"
    ");"
    "CREATE TABLE IF NOT EXISTS attachments ("
    "  id            INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  uuid          TEXT NOT NULL UNIQUE,"
    "  entry_id      INTEGER NOT NULL REFERENCES entries(id) ON DELETE CASCADE,"
    "  kind          TEXT NOT NULL,"
    "  mime_type     TEXT NOT NULL,"
    "  original_name TEXT NOT NULL,"
    "  sha256        TEXT NOT NULL,"
    "  storage_rel   TEXT NOT NULL,"
    "  size_bytes    INTEGER NOT NULL,"
    "  cloud_key     TEXT NOT NULL DEFAULT '',"
    "  created_at    INTEGER NOT NULL,"
    "  deleted_at    INTEGER DEFAULT NULL"
    ");"
    "CREATE INDEX IF NOT EXISTS idx_entries_updated ON entries(updated_at DESC);"
    "CREATE INDEX IF NOT EXISTS idx_attachments_entry ON attachments(entry_id);"
    "CREATE VIRTUAL TABLE IF NOT EXISTS entries_fts USING fts5("
    "  entry_id UNINDEXED,"
    "  title,"
    "  body,"
    "  tags_text,"
    "  tokenize='unicode61'"
    ");";

int gd_c_db_open(const char *path, int64_t len) {
    if (g_db) {
        sqlite3_close(g_db);
        g_db = NULL;
    }
    char *p = dup_slice(path, len);
    if (!p) { set_err("out of memory"); return 0; }

    int rc = sqlite3_open(p, &g_db);
    free(p);
    if (rc != SQLITE_OK) {
        set_sql_err("sqlite3_open");
        if (g_db) { sqlite3_close(g_db); g_db = NULL; }
        return 0;
    }
    char *errmsg = NULL;
    rc = sqlite3_exec(g_db, SCHEMA_SQL, NULL, NULL, &errmsg);
    if (rc != SQLITE_OK) {
        snprintf(g_last_err, sizeof(g_last_err), "schema init: %s", errmsg ? errmsg : "error");
        sqlite3_free(errmsg);
        sqlite3_close(g_db);
        g_db = NULL;
        return 0;
    }
    set_err("");
    return 1;
}

void gd_c_db_close(void) {
    if (g_db) {
        sqlite3_close(g_db);
        g_db = NULL;
    }
}

/* ---- Internal: tags & FTS5 refresh ---- */
static void set_entry_tags(int64_t entry_id, const char *tags_csv) {
    sqlite3_stmt *del = NULL;
    if (sqlite3_prepare_v2(g_db, "DELETE FROM entry_tags WHERE entry_id = ?;", -1, &del, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(del, 1, entry_id);
        sqlite3_step(del);
        sqlite3_finalize(del);
    }
    if (!tags_csv || !*tags_csv) return;

    const char *p = tags_csv;
    while (*p) {
        while (*p == ',' || isspace((unsigned char)*p)) p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ',') p++;
        const char *end = p;
        while (end > start && isspace((unsigned char)end[-1])) end--;
        size_t tlen = (size_t)(end - start);
        if (tlen == 0) continue;

        char *tag = (char *)malloc(tlen + 1);
        if (!tag) continue;
        for (size_t i = 0; i < tlen; ++i) tag[i] = (char)tolower((unsigned char)start[i]);
        tag[tlen] = '\0';

        sqlite3_stmt *ins_tag = NULL;
        if (sqlite3_prepare_v2(g_db, "INSERT OR IGNORE INTO tags(name) VALUES(?);", -1, &ins_tag, NULL) == SQLITE_OK) {
            sqlite3_bind_text(ins_tag, 1, tag, (int)tlen, SQLITE_TRANSIENT);
            sqlite3_step(ins_tag);
            sqlite3_finalize(ins_tag);
        }
        sqlite3_stmt *link = NULL;
        if (sqlite3_prepare_v2(g_db,
            "INSERT OR IGNORE INTO entry_tags(entry_id, tag_id) "
            "SELECT ?, id FROM tags WHERE name = ?;", -1, &link, NULL) == SQLITE_OK) {
            sqlite3_bind_int64(link, 1, entry_id);
            sqlite3_bind_text(link, 2, tag, (int)tlen, SQLITE_TRANSIENT);
            sqlite3_step(link);
            sqlite3_finalize(link);
        }
        free(tag);
    }
}

static void refresh_fts(int64_t entry_id) {
    sqlite3_stmt *del = NULL;
    if (sqlite3_prepare_v2(g_db, "DELETE FROM entries_fts WHERE entry_id = ?;", -1, &del, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(del, 1, entry_id);
        sqlite3_step(del);
        sqlite3_finalize(del);
    }

    sqlite3_stmt *ins = NULL;
    const char *sql =
        "INSERT INTO entries_fts(entry_id, title, body, tags_text) "
        "SELECT e.id, e.title, e.body, "
        "  COALESCE((SELECT group_concat(t.name, ' ') "
        "            FROM entry_tags et JOIN tags t ON t.id = et.tag_id "
        "            WHERE et.entry_id = e.id), '') "
        "FROM entries e WHERE e.id = ? AND e.deleted_at IS NULL;";
    if (sqlite3_prepare_v2(g_db, sql, -1, &ins, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(ins, 1, entry_id);
        sqlite3_step(ins);
        sqlite3_finalize(ins);
    }
}

/* ---- Entry CRUD ---- */
int64_t gd_c_entry_create(
    const char *title, int64_t title_len,
    const char *body, int64_t body_len,
    const char *mood, int64_t mood_len,
    const char *tags_csv, int64_t tags_len
) {
    if (!g_db) { set_err("database not open"); return -1; }
    char uuid[37];
    gen_uuid_v4(uuid);
    int64_t now = (int64_t)time(NULL);

    sqlite3_stmt *st = NULL;
    const char *sql =
        "INSERT INTO entries(uuid, title, body, mood, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?);";
    if (sqlite3_prepare_v2(g_db, sql, -1, &st, NULL) != SQLITE_OK) {
        set_sql_err("entry_create prepare");
        return -1;
    }
    sqlite3_bind_text(st, 1, uuid, 36, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, title ? title : "", (int)title_len, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, body ? body : "", (int)body_len, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 4, mood ? mood : "", (int)mood_len, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 5, now);
    sqlite3_bind_int64(st, 6, now);

    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        set_sql_err("entry_create step");
        return -1;
    }

    int64_t id = sqlite3_last_insert_rowid(g_db);
    if (tags_len > 0) {
        char *tcsv = dup_slice(tags_csv, tags_len);
        if (tcsv) {
            set_entry_tags(id, tcsv);
            free(tcsv);
        }
    }
    refresh_fts(id);
    return id;
}

int gd_c_entry_update(
    int64_t id,
    const char *title, int64_t title_len,
    const char *body, int64_t body_len,
    const char *mood, int64_t mood_len,
    const char *tags_csv, int64_t tags_len,
    int update_tags
) {
    if (!g_db) { set_err("database not open"); return 0; }
    int64_t now = (int64_t)time(NULL);

    sqlite3_stmt *st = NULL;
    const char *sql =
        "UPDATE entries SET title = ?, body = ?, mood = ?, updated_at = ? "
        "WHERE id = ? AND deleted_at IS NULL;";
    if (sqlite3_prepare_v2(g_db, sql, -1, &st, NULL) != SQLITE_OK) {
        set_sql_err("entry_update prepare");
        return 0;
    }
    sqlite3_bind_text(st, 1, title ? title : "", (int)title_len, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, body ? body : "", (int)body_len, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, mood ? mood : "", (int)mood_len, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 4, now);
    sqlite3_bind_int64(st, 5, id);

    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        set_sql_err("entry_update step");
        return 0;
    }
    if (sqlite3_changes(g_db) == 0) {
        set_err("entry not found");
        return 0;
    }

    if (update_tags) {
        char *tcsv = dup_slice(tags_csv, tags_len);
        if (tcsv) {
            set_entry_tags(id, tcsv);
            free(tcsv);
        }
    }
    refresh_fts(id);
    return 1;
}

int gd_c_entry_delete(int64_t id, int hard) {
    if (!g_db) { set_err("database not open"); return 0; }
    sqlite3_stmt *st = NULL;
    if (hard) {
        if (sqlite3_prepare_v2(g_db, "DELETE FROM entries WHERE id = ?;", -1, &st, NULL) != SQLITE_OK) {
            set_sql_err("entry_delete prepare");
            return 0;
        }
        sqlite3_bind_int64(st, 1, id);
    } else {
        int64_t now = (int64_t)time(NULL);
        if (sqlite3_prepare_v2(g_db,
            "UPDATE entries SET deleted_at = ?, updated_at = ? WHERE id = ? AND deleted_at IS NULL;",
            -1, &st, NULL) != SQLITE_OK) {
            set_sql_err("entry_delete prepare");
            return 0;
        }
        sqlite3_bind_int64(st, 1, now);
        sqlite3_bind_int64(st, 2, now);
        sqlite3_bind_int64(st, 3, id);
    }
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        set_sql_err("entry_delete step");
        return 0;
    }
    if (sqlite3_changes(g_db) == 0) {
        set_err("entry not found");
        return 0;
    }
    refresh_fts(id);
    return 1;
}

/* ---- JSON serializers for entries & attachments ---- */
static void emit_tags_array(int64_t entry_id, gd_append_fn append, void *ctx) {
    json_put_raw(append, ctx, "[");
    sqlite3_stmt *st = NULL;
    const char *sql =
        "SELECT t.name FROM entry_tags et JOIN tags t ON t.id = et.tag_id "
        "WHERE et.entry_id = ? ORDER BY t.name;";
    if (sqlite3_prepare_v2(g_db, sql, -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(st, 1, entry_id);
        int first = 1;
        while (sqlite3_step(st) == SQLITE_ROW) {
            if (!first) json_put_raw(append, ctx, ",");
            first = 0;
            json_put_str(append, ctx, (const char *)sqlite3_column_text(st, 0));
        }
        sqlite3_finalize(st);
    }
    json_put_raw(append, ctx, "]");
}

static void emit_attachment_row(sqlite3_stmt *st, gd_append_fn append, void *ctx) {
    json_put_raw(append, ctx, "{\"id\":");
    json_put_i64(append, ctx, sqlite3_column_int64(st, 0));
    json_put_raw(append, ctx, ",\"uuid\":");
    json_put_str(append, ctx, (const char *)sqlite3_column_text(st, 1));
    json_put_raw(append, ctx, ",\"entry_id\":");
    json_put_i64(append, ctx, sqlite3_column_int64(st, 2));
    json_put_raw(append, ctx, ",\"kind\":");
    json_put_str(append, ctx, (const char *)sqlite3_column_text(st, 3));
    json_put_raw(append, ctx, ",\"mime_type\":");
    json_put_str(append, ctx, (const char *)sqlite3_column_text(st, 4));
    json_put_raw(append, ctx, ",\"original_name\":");
    json_put_str(append, ctx, (const char *)sqlite3_column_text(st, 5));
    json_put_raw(append, ctx, ",\"sha256\":");
    json_put_str(append, ctx, (const char *)sqlite3_column_text(st, 6));
    json_put_raw(append, ctx, ",\"storage_rel\":");
    json_put_str(append, ctx, (const char *)sqlite3_column_text(st, 7));
    json_put_raw(append, ctx, ",\"size_bytes\":");
    json_put_i64(append, ctx, sqlite3_column_int64(st, 8));
    json_put_raw(append, ctx, ",\"created_at\":");
    json_put_i64(append, ctx, sqlite3_column_int64(st, 9));
    json_put_raw(append, ctx, "}");
}

static void emit_attachments_array(int64_t entry_id, gd_append_fn append, void *ctx) {
    json_put_raw(append, ctx, "[");
    sqlite3_stmt *st = NULL;
    const char *sql =
        "SELECT id, uuid, entry_id, kind, mime_type, original_name, sha256, storage_rel, size_bytes, created_at "
        "FROM attachments WHERE entry_id = ? AND deleted_at IS NULL ORDER BY id;";
    if (sqlite3_prepare_v2(g_db, sql, -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(st, 1, entry_id);
        int first = 1;
        while (sqlite3_step(st) == SQLITE_ROW) {
            if (!first) json_put_raw(append, ctx, ",");
            first = 0;
            emit_attachment_row(st, append, ctx);
        }
        sqlite3_finalize(st);
    }
    json_put_raw(append, ctx, "]");
}

static void emit_entry_obj(sqlite3_stmt *st, int include_attachments, gd_append_fn append, void *ctx) {
    int64_t id = sqlite3_column_int64(st, 0);
    json_put_raw(append, ctx, "{\"id\":");
    json_put_i64(append, ctx, id);
    json_put_raw(append, ctx, ",\"uuid\":");
    json_put_str(append, ctx, (const char *)sqlite3_column_text(st, 1));
    json_put_raw(append, ctx, ",\"title\":");
    json_put_str(append, ctx, (const char *)sqlite3_column_text(st, 2));
    json_put_raw(append, ctx, ",\"body\":");
    json_put_str(append, ctx, (const char *)sqlite3_column_text(st, 3));
    json_put_raw(append, ctx, ",\"mood\":");
    json_put_str(append, ctx, (const char *)sqlite3_column_text(st, 4));
    json_put_raw(append, ctx, ",\"created_at\":");
    json_put_i64(append, ctx, sqlite3_column_int64(st, 5));
    json_put_raw(append, ctx, ",\"updated_at\":");
    json_put_i64(append, ctx, sqlite3_column_int64(st, 6));
    json_put_raw(append, ctx, ",\"deleted\":");
    json_put_raw(append, ctx, sqlite3_column_type(st, 7) == SQLITE_NULL ? "false" : "true");
    json_put_raw(append, ctx, ",\"tags\":");
    emit_tags_array(id, append, ctx);
    if (include_attachments) {
        json_put_raw(append, ctx, ",\"attachments\":");
        emit_attachments_array(id, append, ctx);
    } else {
        /* attachment_count for compact list view */
        int64_t acnt = 0;
        sqlite3_stmt *cst = NULL;
        if (sqlite3_prepare_v2(g_db,
            "SELECT COUNT(*) FROM attachments WHERE entry_id = ? AND deleted_at IS NULL;",
            -1, &cst, NULL) == SQLITE_OK) {
            sqlite3_bind_int64(cst, 1, id);
            if (sqlite3_step(cst) == SQLITE_ROW) acnt = sqlite3_column_int64(cst, 0);
            sqlite3_finalize(cst);
        }
        json_put_raw(append, ctx, ",\"attachment_count\":");
        json_put_i64(append, ctx, acnt);
    }
    json_put_raw(append, ctx, "}");
}

int gd_c_entry_get_json(int64_t id, gd_append_fn append, void *ctx) {
    if (!g_db) { set_err("database not open"); return 0; }
    sqlite3_stmt *st = NULL;
    const char *sql =
        "SELECT id, uuid, title, body, mood, created_at, updated_at, deleted_at "
        "FROM entries WHERE id = ?;";
    if (sqlite3_prepare_v2(g_db, sql, -1, &st, NULL) != SQLITE_OK) {
        set_sql_err("entry_get prepare");
        return 0;
    }
    sqlite3_bind_int64(st, 1, id);
    int found = 0;
    if (sqlite3_step(st) == SQLITE_ROW) {
        emit_entry_obj(st, 1, append, ctx);
        found = 1;
    } else {
        set_err("entry not found");
    }
    sqlite3_finalize(st);
    return found;
}

int gd_c_entry_list_json(
    const char *tag_filter, int64_t tag_len,
    int64_t limit,
    int include_deleted,
    gd_append_fn append, void *ctx
) {
    if (!g_db) { set_err("database not open"); return 0; }
    if (limit <= 0) limit = 50;

    sqlite3_stmt *st = NULL;
    int rc;
    if (tag_len > 0) {
        const char *sql = include_deleted
            ? "SELECT e.id, e.uuid, e.title, e.body, e.mood, e.created_at, e.updated_at, e.deleted_at "
              "FROM entries e "
              "JOIN entry_tags et ON et.entry_id = e.id "
              "JOIN tags t ON t.id = et.tag_id "
              "WHERE t.name = ? COLLATE NOCASE "
              "ORDER BY e.created_at DESC, e.id DESC LIMIT ?;"
            : "SELECT e.id, e.uuid, e.title, e.body, e.mood, e.created_at, e.updated_at, e.deleted_at "
              "FROM entries e "
              "JOIN entry_tags et ON et.entry_id = e.id "
              "JOIN tags t ON t.id = et.tag_id "
              "WHERE t.name = ? COLLATE NOCASE AND e.deleted_at IS NULL "
              "ORDER BY e.created_at DESC, e.id DESC LIMIT ?;";
        rc = sqlite3_prepare_v2(g_db, sql, -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, tag_filter, (int)tag_len, SQLITE_TRANSIENT);
            sqlite3_bind_int64(st, 2, limit);
        }
    } else {
        const char *sql = include_deleted
            ? "SELECT id, uuid, title, body, mood, created_at, updated_at, deleted_at "
              "FROM entries ORDER BY created_at DESC, id DESC LIMIT ?;"
            : "SELECT id, uuid, title, body, mood, created_at, updated_at, deleted_at "
              "FROM entries WHERE deleted_at IS NULL ORDER BY created_at DESC, id DESC LIMIT ?;";
        rc = sqlite3_prepare_v2(g_db, sql, -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_int64(st, 1, limit);
        }
    }
    if (rc != SQLITE_OK) {
        set_sql_err("entry_list prepare");
        return 0;
    }

    json_put_raw(append, ctx, "[");
    int first = 1;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (!first) json_put_raw(append, ctx, ",");
        first = 0;
        emit_entry_obj(st, 0, append, ctx);
    }
    json_put_raw(append, ctx, "]");
    sqlite3_finalize(st);
    return 1;
}

int gd_c_entry_search_json(
    const char *query, int64_t query_len,
    int64_t limit,
    gd_append_fn append, void *ctx
) {
    if (!g_db) { set_err("database not open"); return 0; }
    if (limit <= 0) limit = 50;

    sqlite3_stmt *st = NULL;
    const char *fts_sql =
        "SELECT e.id, e.uuid, e.title, e.body, e.mood, e.created_at, e.updated_at, e.deleted_at "
        "FROM entries_fts f "
        "JOIN entries e ON e.id = f.entry_id "
        "WHERE entries_fts MATCH ? AND e.deleted_at IS NULL "
        "ORDER BY bm25(entries_fts), e.created_at DESC LIMIT ?;";

    int ok = 0;
    if (sqlite3_prepare_v2(g_db, fts_sql, -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, query ? query : "", (int)query_len, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 2, limit);
        json_put_raw(append, ctx, "[");
        int first = 1;
        int step_rc;
        while ((step_rc = sqlite3_step(st)) == SQLITE_ROW) {
            if (!first) json_put_raw(append, ctx, ",");
            first = 0;
            emit_entry_obj(st, 0, append, ctx);
        }
        if (step_rc == SQLITE_DONE) {
            json_put_raw(append, ctx, "]");
            ok = 1;
        }
        sqlite3_finalize(st);
    }

    if (!ok) {
        set_sql_err("search");
        return 0;
    }
    return 1;
}

/* ---- Media / Attachments (Pictures & Videos) ---- */
static void detect_media_type(const char *filename, const char **out_ext, const char **out_kind, const char **out_mime) {
    const char *dot = strrchr(filename, '.');
    static char ext_buf[16];
    ext_buf[0] = '\0';
    if (dot && dot[1] != '\0') {
        size_t n = strlen(dot + 1);
        if (n >= sizeof(ext_buf)) n = sizeof(ext_buf) - 1;
        for (size_t i = 0; i < n; ++i) ext_buf[i] = (char)tolower((unsigned char)dot[1 + i]);
        ext_buf[n] = '\0';
    }
    *out_ext = ext_buf[0] ? ext_buf : "bin";

    if (strcmp(ext_buf, "jpg") == 0 || strcmp(ext_buf, "jpeg") == 0) { *out_kind = "image"; *out_mime = "image/jpeg"; }
    else if (strcmp(ext_buf, "png") == 0)  { *out_kind = "image"; *out_mime = "image/png"; }
    else if (strcmp(ext_buf, "gif") == 0)  { *out_kind = "image"; *out_mime = "image/gif"; }
    else if (strcmp(ext_buf, "webp") == 0) { *out_kind = "image"; *out_mime = "image/webp"; }
    else if (strcmp(ext_buf, "bmp") == 0)  { *out_kind = "image"; *out_mime = "image/bmp"; }
    else if (strcmp(ext_buf, "heic") == 0) { *out_kind = "image"; *out_mime = "image/heic"; }
    else if (strcmp(ext_buf, "avif") == 0) { *out_kind = "image"; *out_mime = "image/avif"; }
    else if (strcmp(ext_buf, "svg") == 0)  { *out_kind = "image"; *out_mime = "image/svg+xml"; }
    else if (strcmp(ext_buf, "mp4") == 0 || strcmp(ext_buf, "m4v") == 0) { *out_kind = "video"; *out_mime = "video/mp4"; }
    else if (strcmp(ext_buf, "mov") == 0)  { *out_kind = "video"; *out_mime = "video/quicktime"; }
    else if (strcmp(ext_buf, "mkv") == 0)  { *out_kind = "video"; *out_mime = "video/x-matroska"; }
    else if (strcmp(ext_buf, "webm") == 0) { *out_kind = "video"; *out_mime = "video/webm"; }
    else if (strcmp(ext_buf, "avi") == 0)  { *out_kind = "video"; *out_mime = "video/x-msvideo"; }
    else { *out_kind = "file"; *out_mime = "application/octet-stream"; }
}

int gd_c_media_attach(
    int64_t entry_id,
    const char *src_path, int64_t src_len,
    const char *media_dir, int64_t media_dir_len,
    gd_append_fn append, void *ctx
) {
    if (!g_db) { set_err("database not open"); return 0; }

    /* Verify entry exists */
    sqlite3_stmt *chk = NULL;
    int exists = 0;
    if (sqlite3_prepare_v2(g_db, "SELECT 1 FROM entries WHERE id = ? AND deleted_at IS NULL;", -1, &chk, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(chk, 1, entry_id);
        if (sqlite3_step(chk) == SQLITE_ROW) exists = 1;
        sqlite3_finalize(chk);
    }
    if (!exists) {
        set_err("entry not found");
        return 0;
    }

    char *src = dup_slice(src_path, src_len);
    char *mdir = dup_slice(media_dir, media_dir_len);
    if (!src || !mdir) { free(src); free(mdir); set_err("out of memory"); return 0; }

    FILE *in = fopen(src, "rb");
    if (!in) {
        snprintf(g_last_err, sizeof(g_last_err), "cannot open file: %s", src);
        free(src); free(mdir);
        return 0;
    }

    /* Pass 1: compute SHA-256 and file size */
    sha256_ctx_t sctx;
    sha256_init(&sctx);
    uint8_t buf[65536];
    int64_t total_bytes = 0;
    size_t nread;
    while ((nread = fread(buf, 1, sizeof(buf), in)) > 0) {
        sha256_update(&sctx, buf, nread);
        total_bytes += (int64_t)nread;
    }
    char sha_hex[65];
    sha256_final_hex(&sctx, sha_hex);

    const char *base = strrchr(src, '/');
    const char *orig_name = base ? base + 1 : src;
    const char *ext = NULL, *kind = NULL, *mime = NULL;
    detect_media_type(orig_name, &ext, &kind, &mime);

    if (!mkdir_p_c(mdir)) {
        fclose(in);
        free(src); free(mdir);
        set_err("cannot create media directory");
        return 0;
    }

    char storage_rel[128];
    snprintf(storage_rel, sizeof(storage_rel), "media/%s.%s", sha_hex, ext);

    char dst_path[1024];
    snprintf(dst_path, sizeof(dst_path), "%s/%s.%s", mdir, sha_hex, ext);

    /* Copy only if content-addressed blob doesn't already exist */
    struct stat st_dst;
    if (stat(dst_path, &st_dst) != 0) {
        rewind(in);
        FILE *out = fopen(dst_path, "wb");
        if (!out) {
            fclose(in);
            snprintf(g_last_err, sizeof(g_last_err), "cannot write media file: %.900s", dst_path);
            free(src); free(mdir);
            return 0;
        }
        while ((nread = fread(buf, 1, sizeof(buf), in)) > 0) {
            if (fwrite(buf, 1, nread, out) != nread) {
                fclose(out);
                fclose(in);
                unlink(dst_path);
                set_err("failed writing media file");
                free(src); free(mdir);
                return 0;
            }
        }
        fclose(out);
    }
    fclose(in);

    char uuid[37];
    gen_uuid_v4(uuid);
    int64_t now = (int64_t)time(NULL);

    sqlite3_stmt *ins = NULL;
    const char *sql =
        "INSERT INTO attachments(uuid, entry_id, kind, mime_type, original_name, sha256, storage_rel, size_bytes, created_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?);";
    if (sqlite3_prepare_v2(g_db, sql, -1, &ins, NULL) != SQLITE_OK) {
        set_sql_err("media_attach prepare");
        free(src); free(mdir);
        return 0;
    }
    sqlite3_bind_text(ins, 1, uuid, 36, SQLITE_TRANSIENT);
    sqlite3_bind_int64(ins, 2, entry_id);
    sqlite3_bind_text(ins, 3, kind, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(ins, 4, mime, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(ins, 5, orig_name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(ins, 6, sha_hex, 64, SQLITE_TRANSIENT);
    sqlite3_bind_text(ins, 7, storage_rel, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(ins, 8, total_bytes);
    sqlite3_bind_int64(ins, 9, now);

    int rc = sqlite3_step(ins);
    sqlite3_finalize(ins);
    if (rc != SQLITE_DONE) {
        set_sql_err("media_attach step");
        free(src); free(mdir);
        return 0;
    }
    int64_t att_id = sqlite3_last_insert_rowid(g_db);

    json_put_raw(append, ctx, "{\"id\":");
    json_put_i64(append, ctx, att_id);
    json_put_raw(append, ctx, ",\"uuid\":");
    json_put_str(append, ctx, uuid);
    json_put_raw(append, ctx, ",\"entry_id\":");
    json_put_i64(append, ctx, entry_id);
    json_put_raw(append, ctx, ",\"kind\":");
    json_put_str(append, ctx, kind);
    json_put_raw(append, ctx, ",\"mime_type\":");
    json_put_str(append, ctx, mime);
    json_put_raw(append, ctx, ",\"original_name\":");
    json_put_str(append, ctx, orig_name);
    json_put_raw(append, ctx, ",\"sha256\":");
    json_put_str(append, ctx, sha_hex);
    json_put_raw(append, ctx, ",\"storage_rel\":");
    json_put_str(append, ctx, storage_rel);
    json_put_raw(append, ctx, ",\"size_bytes\":");
    json_put_i64(append, ctx, total_bytes);
    json_put_raw(append, ctx, "}");

    free(src);
    free(mdir);
    return 1;
}

int gd_c_media_list_json(int64_t entry_id, gd_append_fn append, void *ctx) {
    if (!g_db) { set_err("database not open"); return 0; }
    sqlite3_stmt *st = NULL;
    int rc;
    if (entry_id > 0) {
        const char *sql =
            "SELECT id, uuid, entry_id, kind, mime_type, original_name, sha256, storage_rel, size_bytes, created_at "
            "FROM attachments WHERE entry_id = ? AND deleted_at IS NULL ORDER BY id;";
        rc = sqlite3_prepare_v2(g_db, sql, -1, &st, NULL);
        if (rc == SQLITE_OK) sqlite3_bind_int64(st, 1, entry_id);
    } else {
        const char *sql =
            "SELECT id, uuid, entry_id, kind, mime_type, original_name, sha256, storage_rel, size_bytes, created_at "
            "FROM attachments WHERE deleted_at IS NULL ORDER BY id DESC LIMIT 100;";
        rc = sqlite3_prepare_v2(g_db, sql, -1, &st, NULL);
    }
    if (rc != SQLITE_OK) {
        set_sql_err("media_list prepare");
        return 0;
    }
    json_put_raw(append, ctx, "[");
    int first = 1;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (!first) json_put_raw(append, ctx, ",");
        first = 0;
        emit_attachment_row(st, append, ctx);
    }
    json_put_raw(append, ctx, "]");
    sqlite3_finalize(st);
    return 1;
}

int gd_c_media_get_path(
    int64_t attachment_id,
    const char *base_dir, int64_t base_len,
    gd_append_fn append, void *ctx
) {
    if (!g_db) { set_err("database not open"); return 0; }
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(g_db,
        "SELECT storage_rel FROM attachments WHERE id = ? AND deleted_at IS NULL;",
        -1, &st, NULL) != SQLITE_OK) {
        set_sql_err("media_get_path prepare");
        return 0;
    }
    sqlite3_bind_int64(st, 1, attachment_id);
    int ok = 0;
    if (sqlite3_step(st) == SQLITE_ROW) {
        const char *rel = (const char *)sqlite3_column_text(st, 0);
        append(ctx, base_dir, base_len);
        append(ctx, "/", 1);
        append(ctx, rel, (int64_t)strlen(rel));
        ok = 1;
    } else {
        set_err("attachment not found");
    }
    sqlite3_finalize(st);
    return ok;
}

int gd_c_media_delete(int64_t attachment_id, int hard) {
    if (!g_db) { set_err("database not open"); return 0; }
    sqlite3_stmt *st = NULL;
    if (hard) {
        if (sqlite3_prepare_v2(g_db, "DELETE FROM attachments WHERE id = ?;", -1, &st, NULL) != SQLITE_OK) {
            set_sql_err("media_delete prepare");
            return 0;
        }
        sqlite3_bind_int64(st, 1, attachment_id);
    } else {
        int64_t now = (int64_t)time(NULL);
        if (sqlite3_prepare_v2(g_db,
            "UPDATE attachments SET deleted_at = ? WHERE id = ? AND deleted_at IS NULL;",
            -1, &st, NULL) != SQLITE_OK) {
            set_sql_err("media_delete prepare");
            return 0;
        }
        sqlite3_bind_int64(st, 1, now);
        sqlite3_bind_int64(st, 2, attachment_id);
    }
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE || sqlite3_changes(g_db) == 0) {
        set_err("attachment not found");
        return 0;
    }
    return 1;
}

/* ---- Stats ---- */
static int64_t query_i64(const char *sql) {
    sqlite3_stmt *st = NULL;
    int64_t v = 0;
    if (sqlite3_prepare_v2(g_db, sql, -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int64(st, 0);
        sqlite3_finalize(st);
    }
    return v;
}

int gd_c_stats_json(const char *db_path, int64_t db_path_len, gd_append_fn append, void *ctx) {
    if (!g_db) { set_err("database not open"); return 0; }
    int64_t db_bytes = 0;
    char *p = dup_slice(db_path, db_path_len);
    if (p) {
        struct stat st;
        if (stat(p, &st) == 0) db_bytes = (int64_t)st.st_size;
        free(p);
    }
    json_put_raw(append, ctx, "{\"entries\":");
    json_put_i64(append, ctx, query_i64("SELECT COUNT(*) FROM entries WHERE deleted_at IS NULL;"));
    json_put_raw(append, ctx, ",\"deleted_entries\":");
    json_put_i64(append, ctx, query_i64("SELECT COUNT(*) FROM entries WHERE deleted_at IS NOT NULL;"));
    json_put_raw(append, ctx, ",\"tags\":");
    json_put_i64(append, ctx, query_i64("SELECT COUNT(*) FROM tags;"));
    json_put_raw(append, ctx, ",\"attachments\":");
    json_put_i64(append, ctx, query_i64("SELECT COUNT(*) FROM attachments WHERE deleted_at IS NULL;"));
    json_put_raw(append, ctx, ",\"images\":");
    json_put_i64(append, ctx, query_i64("SELECT COUNT(*) FROM attachments WHERE kind = 'image' AND deleted_at IS NULL;"));
    json_put_raw(append, ctx, ",\"videos\":");
    json_put_i64(append, ctx, query_i64("SELECT COUNT(*) FROM attachments WHERE kind = 'video' AND deleted_at IS NULL;"));
    json_put_raw(append, ctx, ",\"media_bytes\":");
    json_put_i64(append, ctx, query_i64("SELECT COALESCE(SUM(size_bytes), 0) FROM attachments WHERE deleted_at IS NULL;"));
    json_put_raw(append, ctx, ",\"db_bytes\":");
    json_put_i64(append, ctx, db_bytes);
    json_put_raw(append, ctx, "}");
    return 1;
}

/* ---- OS Helpers ---- */
void gd_c_format_time(int64_t epoch_sec, gd_append_fn append, void *ctx) {
    time_t t = (time_t)epoch_sec;
    struct tm tm_buf;
    if (localtime_r(&t, &tm_buf)) {
        char buf[32];
        size_t n = strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm_buf);
        append(ctx, buf, (int64_t)n);
    }
}

int gd_c_open_with_os(const char *path, int64_t len) {
    char *p = dup_slice(path, len);
    if (!p) return 0;
    pid_t pid = fork();
    if (pid == 0) {
#ifdef __APPLE__
        const char *opener = "open";
#else
        const char *opener = "xdg-open";
#endif
        char *argv[] = { (char *)opener, p, NULL };
        execvp(opener, argv);
        _exit(127);
    }
    free(p);
    return pid > 0 ? 1 : 0;
}

int gd_c_edit_in_editor(const char *initial, int64_t initial_len, gd_append_fn append, void *ctx) {
    char tmpl[] = "/tmp/goosediary_XXXXXX";
    int fd = mkstemp(tmpl);
    if (fd < 0) {
        set_err("cannot create temp file for editor");
        return 0;
    }
    if (initial && initial_len > 0) {
        ssize_t w = write(fd, initial, (size_t)initial_len);
        (void)w;
    }
    close(fd);

    const char *editor = getenv("VISUAL");
    if (!editor || !*editor) editor = getenv("EDITOR");
    if (!editor || !*editor) editor = "vi";

    pid_t pid = fork();
    if (pid == 0) {
        char *argv[] = { (char *)editor, tmpl, NULL };
        execvp(editor, argv);
        _exit(127);
    }
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) < 0) {
        unlink(tmpl);
        set_err("failed to launch editor");
        return 0;
    }

    FILE *f = fopen(tmpl, "rb");
    if (!f) {
        unlink(tmpl);
        set_err("cannot read back edited file");
        return 0;
    }
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        append(ctx, buf, (int64_t)n);
    }
    fclose(f);
    unlink(tmpl);
    return 1;
}
