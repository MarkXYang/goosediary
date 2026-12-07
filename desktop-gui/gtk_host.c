/*
 * goosediary - Phase 3 Desktop GUI (GTK4 host)
 * Connects directly to the shared C/SQLite3 core and Goose sync engine.
 */

#define GD_GTK_HOST_IMPLEMENTATION
#include <gtk/gtk.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*gd_append_fn)(void *ctx, const char *data, int64_t len);

/* Generated Goose host header (goose_init, goose_exit, gui_init, gui_do_sync, gui_close) */
#include "../build/goosediary_gui.h"

/* Bridge state between C host and Goose exports */
static char g_init_dir[1024] = {0};
static char g_resolved_dir[1024] = {0};
static char g_sync_msg[1024] = {0};

void gd_gui_c_get_init_dir(gd_append_fn append, void *ctx) {
    if (g_init_dir[0] != '\0') {
        append(ctx, g_init_dir, (int64_t)strlen(g_init_dir));
    }
}

void gd_gui_c_set_resolved_dir(const char *dir, int64_t len) {
    if (len < 0) len = 0;
    if (len >= (int64_t)sizeof(g_resolved_dir)) len = (int64_t)sizeof(g_resolved_dir) - 1;
    if (len > 0 && dir) memcpy(g_resolved_dir, dir, (size_t)len);
    g_resolved_dir[len] = '\0';
}

void gd_gui_c_set_sync_msg(const char *msg, int64_t len) {
    if (len < 0) len = 0;
    if (len >= (int64_t)sizeof(g_sync_msg)) len = (int64_t)sizeof(g_sync_msg) - 1;
    if (len > 0 && msg) memcpy(g_sync_msg, msg, (size_t)len);
    g_sync_msg[len] = '\0';
}

/* Shared C shim symbols from core/c_shims/diary_shim.c */
extern void    gd_c_last_error(gd_append_fn append, void *ctx);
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
extern int     gd_c_media_get_path(int64_t att_id, const char *base, int64_t base_len,
                                   gd_append_fn append, void *ctx);
extern int     gd_c_media_delete(int64_t att_id, int hard);
extern void    gd_c_format_time(int64_t epoch_sec, gd_append_fn append, void *ctx);
extern int     gd_c_open_with_os(const char *path, int64_t len);
extern int     gd_c_sync_set_config(const char *url, int64_t url_len, const char *tok, int64_t tok_len, int set_tok);
extern int     gd_c_sync_set_enc_key(const char *key, int64_t key_len);
extern int     gd_c_sync_get_config_json(gd_append_fn append, void *ctx);

/* ---- Simple dynamic string collector for gd_append_fn ---- */
static void gstring_append_cb(void *ctx, const char *data, int64_t len) {
    GString *s = (GString *)ctx;
    if (len > 0) g_string_append_len(s, data, (gssize)len);
}

/* ---- Minimal self-contained JSON helpers for our known shim schema ---- */

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    return p;
}

/* Decodes a JSON string starting at *pp == '"', advancing *pp past closing '"' */
static char *parse_json_string(const char **pp) {
    const char *p = skip_ws(*pp);
    if (*p != '"') return g_strdup("");
    p++;
    GString *out = g_string_new("");
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) {
            p++;
            switch (*p) {
                case '"':  g_string_append_c(out, '"'); break;
                case '\\': g_string_append_c(out, '\\'); break;
                case '/':  g_string_append_c(out, '/'); break;
                case 'n':  g_string_append_c(out, '\n'); break;
                case 'r':  g_string_append_c(out, '\r'); break;
                case 't':  g_string_append_c(out, '\t'); break;
                case 'u':
                    if (p[1] && p[2] && p[3] && p[4]) {
                        char hex[5] = { p[1], p[2], p[3], p[4], '\0' };
                        gunichar ch = (gunichar)strtoul(hex, NULL, 16);
                        g_string_append_unichar(out, ch);
                        p += 4;
                    }
                    break;
                default: g_string_append_c(out, *p); break;
            }
            p++;
        } else {
            g_string_append_c(out, *p++);
        }
    }
    if (*p == '"') p++;
    *pp = p;
    return g_string_free(out, FALSE);
}

/* Skips any JSON value (string, object, array, primitive) */
static void skip_json_value(const char **pp) {
    const char *p = skip_ws(*pp);
    if (*p == '"') {
        char *tmp = parse_json_string(&p);
        g_free(tmp);
    } else if (*p == '{' || *p == '[') {
        char open = *p, close = (*p == '{') ? '}' : ']';
        int depth = 1;
        p++;
        while (*p && depth > 0) {
            if (*p == '"') {
                char *tmp = parse_json_string(&p);
                g_free(tmp);
            } else {
                if (*p == open) depth++;
                else if (*p == close) depth--;
                p++;
            }
        }
    } else {
        while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n' && *p != '\r' && *p != '\t') p++;
    }
    *pp = p;
}

/* Finds a top-level key inside a JSON object string (starting at '{') and returns pointer to its value */
static const char *json_find_key(const char *obj, const char *key) {
    const char *p = skip_ws(obj);
    if (*p != '{') return NULL;
    p++;
    while (*p) {
        p = skip_ws(p);
        if (*p == '}') return NULL;
        if (*p == ',') { p++; continue; }
        if (*p != '"') return NULL;
        char *k = parse_json_string(&p);
        p = skip_ws(p);
        if (*p == ':') p++;
        p = skip_ws(p);
        if (strcmp(k, key) == 0) {
            g_free(k);
            return p;
        }
        g_free(k);
        skip_json_value(&p);
    }
    return NULL;
}

static char *json_get_str(const char *obj, const char *key) {
    const char *v = json_find_key(obj, key);
    if (!v || *v != '"') return g_strdup("");
    return parse_json_string(&v);
}

static int64_t json_get_i64(const char *obj, const char *key) {
    const char *v = json_find_key(obj, key);
    if (!v) return 0;
    return (int64_t)strtoll(v, NULL, 10);
}

static char *json_get_tags_csv(const char *obj) {
    const char *v = json_find_key(obj, "tags");
    if (!v || *v != '[') return g_strdup("");
    v++;
    GString *csv = g_string_new("");
    gboolean first = TRUE;
    while (*v) {
        v = skip_ws(v);
        if (*v == ']') break;
        if (*v == ',') { v++; continue; }
        if (*v == '"') {
            char *t = parse_json_string(&v);
            if (!first) g_string_append(csv, ", ");
            first = FALSE;
            g_string_append(csv, t);
            g_free(t);
        } else {
            skip_json_value(&v);
        }
    }
    return g_string_free(csv, FALSE);
}

static char *format_size_human(int64_t bytes) {
    if (bytes < 1024) return g_strdup_printf("%lld B", (long long)bytes);
    if (bytes < 1024 * 1024) return g_strdup_printf("%.1f KB", bytes / 1024.0);
    return g_strdup_printf("%.1f MB", bytes / (1024.0 * 1024.0));
}

/* ---- Application state ---- */

typedef struct {
    char *data_dir;
    char *media_dir;

    GtkWidget *window;
    GtkWidget *search_entry;
    GtkWidget *list_box;
    GtkWidget *title_entry;
    GtkWidget *mood_entry;
    GtkWidget *tags_entry;
    GtkWidget *meta_label;
    GtkWidget *body_view;
    GtkWidget *media_flow;
    GtkWidget *media_frame;
    GtkWidget *status_label;
    GtkWidget *save_btn;
    GtkWidget *restore_btn;
    GtkWidget *delete_btn;
    GtkWidget *attach_btn;
    GtkWidget *trash_toggle;

    int64_t current_id;
    gboolean suppress_select;
    gboolean trash_mode;
} DiaryApp;

static DiaryApp g_app = {0};

static void set_status(const char *msg) {
    if (g_app.status_label) {
        gtk_label_set_text(GTK_LABEL(g_app.status_label), msg ? msg : "");
    }
}

static void refresh_timeline(int64_t select_id);
static void load_entry(int64_t id);

/* ---- Media card callbacks ---- */

static void on_open_media_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    int64_t att_id = GPOINTER_TO_INT(user_data);
    GString *path = g_string_new("");
    if (gd_c_media_get_path(att_id, g_app.data_dir, (int64_t)strlen(g_app.data_dir), gstring_append_cb, path)) {
        gd_c_open_with_os(path->str, (int64_t)path->len);
        char *msg = g_strdup_printf("Opened attachment #%lld", (long long)att_id);
        set_status(msg);
        g_free(msg);
    }
    g_string_free(path, TRUE);
}

static void on_remove_media_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    int64_t att_id = GPOINTER_TO_INT(user_data);
    if (gd_c_media_delete(att_id, 0)) {
        set_status("Attachment removed.");
        if (g_app.current_id > 0) {
            load_entry(g_app.current_id);
            refresh_timeline(g_app.current_id);
        }
    }
}

static void populate_attachments(const char *entry_json) {
    /* Clear existing children */
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(g_app.media_flow)) != NULL) {
        gtk_flow_box_remove(GTK_FLOW_BOX(g_app.media_flow), child);
    }

    const char *p = json_find_key(entry_json, "attachments");
    if (!p || *p != '[') {
        gtk_widget_set_visible(g_app.media_frame, FALSE);
        return;
    }
    p++;
    int count = 0;
    while (*p) {
        p = skip_ws(p);
        if (*p == ']') break;
        if (*p == ',') { p++; continue; }
        if (*p != '{') { skip_json_value(&p); continue; }

        const char *obj_start = p;
        skip_json_value(&p);

        int64_t att_id = json_get_i64(obj_start, "id");
        char *kind = json_get_str(obj_start, "kind");
        char *name = json_get_str(obj_start, "original_name");
        char *rel  = json_get_str(obj_start, "storage_rel");
        int64_t sz = json_get_i64(obj_start, "size_bytes");
        char *sz_s = format_size_human(sz);
        char *full_path = g_strdup_printf("%s/%s", g_app.data_dir, rel);

        GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
        gtk_widget_add_css_class(card, "media-card");
        gtk_widget_set_size_request(card, 148, -1);

        if (strcmp(kind, "image") == 0 && g_file_test(full_path, G_FILE_TEST_EXISTS)) {
            GtkWidget *pic = gtk_picture_new_for_filename(full_path);
            gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_COVER);
            gtk_widget_set_size_request(pic, 140, 96);
            gtk_box_append(GTK_BOX(card), pic);
        } else {
            const char *icon_name = (strcmp(kind, "video") == 0) ? "video-x-generic" : "text-x-generic";
            GtkWidget *icon = gtk_image_new_from_icon_name(icon_name);
            gtk_image_set_pixel_size(GTK_IMAGE(icon), 48);
            gtk_widget_set_size_request(icon, 140, 96);
            gtk_box_append(GTK_BOX(card), icon);
        }

        char *caption = g_strdup_printf("%s (%s)", name, sz_s);
        GtkWidget *lbl = gtk_label_new(caption);
        gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_max_width_chars(GTK_LABEL(lbl), 18);
        gtk_box_append(GTK_BOX(card), lbl);
        g_free(caption);

        GtkWidget *btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
        gtk_widget_set_halign(btns, GTK_ALIGN_CENTER);
        GtkWidget *open_b = gtk_button_new_with_label(strcmp(kind, "video") == 0 ? "Play" : "Open");
        g_signal_connect(open_b, "clicked", G_CALLBACK(on_open_media_clicked), GINT_TO_POINTER((int)att_id));
        GtkWidget *rm_b = gtk_button_new_with_label("×");
        gtk_widget_set_tooltip_text(rm_b, "Remove attachment");
        g_signal_connect(rm_b, "clicked", G_CALLBACK(on_remove_media_clicked), GINT_TO_POINTER((int)att_id));
        gtk_box_append(GTK_BOX(btns), open_b);
        gtk_box_append(GTK_BOX(btns), rm_b);
        gtk_box_append(GTK_BOX(card), btns);

        gtk_flow_box_append(GTK_FLOW_BOX(g_app.media_flow), card);
        count++;

        g_free(kind); g_free(name); g_free(rel); g_free(sz_s); g_free(full_path);
    }
    gtk_widget_set_visible(g_app.media_frame, count > 0);
}

/* ---- Load entry into editor pane ---- */

static void clear_editor(void) {
    g_app.current_id = 0;
    gtk_editable_set_text(GTK_EDITABLE(g_app.title_entry), "");
    gtk_editable_set_text(GTK_EDITABLE(g_app.mood_entry), "");
    gtk_editable_set_text(GTK_EDITABLE(g_app.tags_entry), "");
    gtk_label_set_text(GTK_LABEL(g_app.meta_label), "Select an entry or click '+ New'");
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_app.body_view));
    gtk_text_buffer_set_text(buf, "", 0);
    gtk_widget_set_visible(g_app.media_frame, FALSE);
    gtk_widget_set_sensitive(g_app.save_btn, FALSE);
    gtk_widget_set_visible(g_app.save_btn, !g_app.trash_mode);
    gtk_widget_set_visible(g_app.restore_btn, g_app.trash_mode);
    gtk_widget_set_sensitive(g_app.restore_btn, FALSE);
    gtk_button_set_label(GTK_BUTTON(g_app.delete_btn), g_app.trash_mode ? "Delete Forever" : "Delete");
    gtk_widget_set_sensitive(g_app.delete_btn, FALSE);
    gtk_widget_set_sensitive(g_app.attach_btn, FALSE);
}

static void load_entry(int64_t id) {
    GString *raw = g_string_new("");
    if (!gd_c_entry_get_json(id, gstring_append_cb, raw)) {
        g_string_free(raw, TRUE);
        clear_editor();
        return;
    }

    g_app.current_id = id;
    char *title = json_get_str(raw->str, "title");
    char *body  = json_get_str(raw->str, "body");
    char *mood  = json_get_str(raw->str, "mood");
    char *tags  = json_get_tags_csv(raw->str);
    char *uuid  = json_get_str(raw->str, "uuid");
    int64_t created = json_get_i64(raw->str, "created_at");
    int64_t updated = json_get_i64(raw->str, "updated_at");

    GString *ts_c = g_string_new("");
    GString *ts_u = g_string_new("");
    gd_c_format_time(created, gstring_append_cb, ts_c);
    gd_c_format_time(updated, gstring_append_cb, ts_u);

    char *meta = g_strdup_printf("#%lld  •  Created: %s  •  Updated: %s  •  UUID: %.8s…",
                                 (long long)id, ts_c->str, ts_u->str, uuid);
    gtk_label_set_text(GTK_LABEL(g_app.meta_label), meta);
    gtk_editable_set_text(GTK_EDITABLE(g_app.title_entry), title);
    gtk_editable_set_text(GTK_EDITABLE(g_app.mood_entry), mood);
    gtk_editable_set_text(GTK_EDITABLE(g_app.tags_entry), tags);

    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_app.body_view));
    gtk_text_buffer_set_text(buf, body, -1);

    populate_attachments(raw->str);

    gtk_widget_set_visible(g_app.save_btn, !g_app.trash_mode);
    gtk_widget_set_sensitive(g_app.save_btn, !g_app.trash_mode);
    gtk_widget_set_visible(g_app.restore_btn, g_app.trash_mode);
    gtk_widget_set_sensitive(g_app.restore_btn, g_app.trash_mode);
    gtk_button_set_label(GTK_BUTTON(g_app.delete_btn), g_app.trash_mode ? "Delete Forever" : "Delete");
    gtk_widget_set_sensitive(g_app.delete_btn, TRUE);
    gtk_widget_set_sensitive(g_app.attach_btn, !g_app.trash_mode);

    g_free(meta); g_free(title); g_free(body); g_free(mood); g_free(tags); g_free(uuid);
    g_string_free(ts_c, TRUE); g_string_free(ts_u, TRUE);
    g_string_free(raw, TRUE);
}

/* ---- Timeline refresh ---- */

static void on_row_selected(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    (void)box; (void)user_data;
    if (g_app.suppress_select || !row) return;
    int64_t id = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "entry-id"));
    if (id > 0) load_entry(id);
}

static void refresh_timeline(int64_t select_id) {
    g_app.suppress_select = TRUE;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(g_app.list_box)) != NULL) {
        gtk_list_box_remove(GTK_LIST_BOX(g_app.list_box), child);
    }

    const char *q = gtk_editable_get_text(GTK_EDITABLE(g_app.search_entry));
    GString *raw = g_string_new("");
    if (g_app.trash_mode) {
        gd_c_entry_list_trash_json(100, gstring_append_cb, raw);
    } else if (q && *q) {
        gd_c_entry_search_json(q, (int64_t)strlen(q), 100, gstring_append_cb, raw);
    } else {
        gd_c_entry_list_json("", 0, 100, 0, gstring_append_cb, raw);
    }

    GtkListBoxRow *to_select = NULL;
    const char *p = skip_ws(raw->str);
    if (*p == '[') {
        p++;
        while (*p) {
            p = skip_ws(p);
            if (*p == ']') break;
            if (*p == ',') { p++; continue; }
            if (*p != '{') { skip_json_value(&p); continue; }

            const char *obj_start = p;
            skip_json_value(&p);

            int64_t id = json_get_i64(obj_start, "id");
            char *title = json_get_str(obj_start, "title");
            char *mood = json_get_str(obj_start, "mood");
            char *tags = json_get_tags_csv(obj_start);
            int64_t created = json_get_i64(obj_start, "created_at");
            int64_t acnt = json_get_i64(obj_start, "attachment_count");

            GString *ts = g_string_new("");
            gd_c_format_time(created, gstring_append_cb, ts);

            GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
            gtk_widget_set_margin_top(row_box, 6);
            gtk_widget_set_margin_bottom(row_box, 6);
            gtk_widget_set_margin_start(row_box, 8);
            gtk_widget_set_margin_end(row_box, 8);

            const char *disp_title = (title && *title) ? title : "(untitled)";
            GtkWidget *t_lbl = gtk_label_new(disp_title);
            gtk_label_set_xalign(GTK_LABEL(t_lbl), 0.0f);
            gtk_label_set_ellipsize(GTK_LABEL(t_lbl), PANGO_ELLIPSIZE_END);
            gtk_widget_add_css_class(t_lbl, "entry-title");

            GString *sub = g_string_new(ts->str);
            if (mood && *mood) g_string_append_printf(sub, " • %s", mood);
            if (acnt > 0) g_string_append_printf(sub, " • 📎%lld", (long long)acnt);
            if (tags && *tags) g_string_append_printf(sub, " • %s", tags);

            GtkWidget *s_lbl = gtk_label_new(sub->str);
            gtk_label_set_xalign(GTK_LABEL(s_lbl), 0.0f);
            gtk_label_set_ellipsize(GTK_LABEL(s_lbl), PANGO_ELLIPSIZE_END);
            gtk_widget_add_css_class(s_lbl, "dim-label");

            gtk_box_append(GTK_BOX(row_box), t_lbl);
            gtk_box_append(GTK_BOX(row_box), s_lbl);

            GtkWidget *row = gtk_list_box_row_new();
            gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), row_box);
            g_object_set_data(G_OBJECT(row), "entry-id", GINT_TO_POINTER((int)id));
            gtk_list_box_append(GTK_LIST_BOX(g_app.list_box), row);

            if (select_id > 0 && id == select_id) to_select = GTK_LIST_BOX_ROW(row);
            else if (!to_select && select_id == 0) to_select = GTK_LIST_BOX_ROW(row);

            g_free(title); g_free(mood); g_free(tags);
            g_string_free(ts, TRUE); g_string_free(sub, TRUE);
        }
    }
    g_string_free(raw, TRUE);
    g_app.suppress_select = FALSE;

    if (to_select) {
        gtk_list_box_select_row(GTK_LIST_BOX(g_app.list_box), to_select);
        int64_t sid = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(to_select), "entry-id"));
        load_entry(sid);
    } else {
        clear_editor();
    }
}

/* ---- Toolbar & Editor actions ---- */

static void on_search_changed(GtkSearchEntry *entry, gpointer user_data) {
    (void)entry; (void)user_data;
    refresh_timeline(g_app.current_id);
}

static void on_new_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    int64_t id = gd_c_entry_create("New Entry", 9, "", 0, "", 0, "", 0);
    if (id > 0) {
        refresh_timeline(id);
        gtk_widget_grab_focus(g_app.title_entry);
        set_status("Created new entry.");
    }
}

static void on_save_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    if (g_app.current_id <= 0) return;

    const char *title = gtk_editable_get_text(GTK_EDITABLE(g_app.title_entry));
    const char *mood  = gtk_editable_get_text(GTK_EDITABLE(g_app.mood_entry));
    const char *tags  = gtk_editable_get_text(GTK_EDITABLE(g_app.tags_entry));

    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_app.body_view));
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buf, &start, &end);
    char *body = gtk_text_buffer_get_text(buf, &start, &end, FALSE);

    if (gd_c_entry_update(g_app.current_id,
                          title, (int64_t)strlen(title),
                          body,  (int64_t)strlen(body),
                          mood,  (int64_t)strlen(mood),
                          tags,  (int64_t)strlen(tags), 1)) {
        refresh_timeline(g_app.current_id);
        set_status("Saved.");
    } else {
        set_status("Save failed.");
    }
    g_free(body);
}

static void on_delete_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    if (g_app.current_id <= 0) return;
    int hard = g_app.trash_mode ? 1 : 0;
    if (gd_c_entry_delete(g_app.current_id, hard)) {
        g_app.current_id = 0;
        refresh_timeline(0);
        set_status(hard ? "Permanently deleted entry." : "Moved entry to Trash (sync tombstone recorded).");
    }
}

static void on_restore_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    if (g_app.current_id <= 0) return;
    if (gd_c_entry_restore(g_app.current_id)) {
        g_app.current_id = 0;
        refresh_timeline(0);
        set_status("Entry restored from Trash.");
    }
}

static void on_trash_toggled(GtkToggleButton *btn, gpointer user_data) {
    (void)user_data;
    g_app.trash_mode = gtk_toggle_button_get_active(btn);
    g_app.current_id = 0;
    gtk_widget_set_sensitive(g_app.search_entry, !g_app.trash_mode);
    refresh_timeline(0);
    set_status(g_app.trash_mode ? "Viewing Trash (select an entry to Restore or Delete Forever)." : "Ready.");
}

static void on_attach_file_done(GObject *source, GAsyncResult *res, gpointer user_data) {
    (void)user_data;
    GtkFileDialog *dialog = GTK_FILE_DIALOG(source);
    GError *err = NULL;
    GFile *file = gtk_file_dialog_open_finish(dialog, res, &err);
    if (!file) {
        if (err) g_error_free(err);
        return;
    }
    char *path = g_file_get_path(file);
    if (path && g_app.current_id > 0) {
        GString *out = g_string_new("");
        if (gd_c_media_attach(g_app.current_id, path, (int64_t)strlen(path),
                              g_app.media_dir, (int64_t)strlen(g_app.media_dir),
                              gstring_append_cb, out)) {
            load_entry(g_app.current_id);
            refresh_timeline(g_app.current_id);
            set_status("Attached media file.");
        } else {
            GString *e = g_string_new("Attach failed: ");
            gd_c_last_error(gstring_append_cb, e);
            set_status(e->str);
            g_string_free(e, TRUE);
        }
        g_string_free(out, TRUE);
    }
    g_free(path);
    g_object_unref(file);
}

static void on_attach_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    if (g_app.current_id <= 0) return;
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Attach Picture, Video, or File");
    gtk_file_dialog_open(dialog, GTK_WINDOW(g_app.window), NULL, on_attach_file_done, NULL);
    g_object_unref(dialog);
}

static void on_sync_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    set_status("Syncing...");
    g_sync_msg[0] = '\0';
    int ok = (int)gui_do_sync(0);
    set_status(g_sync_msg[0] ? g_sync_msg : (ok ? "Sync complete." : "Sync failed."));
    if (ok) {
        refresh_timeline(g_app.current_id);
    }
}

/* ---- Sync Settings Dialog ---- */

typedef struct {
    GtkWidget *dialog;
    GtkWidget *url_entry;
    GtkWidget *tok_entry;
    GtkWidget *key_entry;
} SyncSettingsCtx;

static void on_sync_settings_save(GtkButton *btn, gpointer user_data) {
    (void)btn;
    SyncSettingsCtx *ctx = (SyncSettingsCtx *)user_data;
    const char *url = gtk_editable_get_text(GTK_EDITABLE(ctx->url_entry));
    const char *tok = gtk_editable_get_text(GTK_EDITABLE(ctx->tok_entry));
    const char *key = gtk_editable_get_text(GTK_EDITABLE(ctx->key_entry));
    gd_c_sync_set_config(url, (int64_t)strlen(url), tok, (int64_t)strlen(tok), 1);
    gd_c_sync_set_enc_key(key, (int64_t)strlen(key));
    set_status(key[0] ? "Saved sync settings (E2EE enabled)." : "Saved sync settings.");
    gtk_window_destroy(GTK_WINDOW(ctx->dialog));
    g_free(ctx);
}

static void on_sync_settings_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    GString *cfg = g_string_new("");
    gd_c_sync_get_config_json(gstring_append_cb, cfg);
    char *cur_url = json_get_str(cfg->str, "remote_url");
    char *cur_tok = json_get_str(cfg->str, "auth_token");
    char *cur_key = json_get_str(cfg->str, "enc_key");
    g_string_free(cfg, TRUE);

    GtkWidget *dlg = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dlg), "Sync & E2EE Settings");
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(g_app.window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 440, 260);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(box, 16);
    gtk_widget_set_margin_bottom(box, 16);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);

    GtkWidget *url_lbl = gtk_label_new("Sync Server URL (e.g. http://10.0.0.170:8080):");
    gtk_label_set_xalign(GTK_LABEL(url_lbl), 0.0f);
    GtkWidget *url_e = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(url_e), cur_url);

    GtkWidget *tok_lbl = gtk_label_new("Auth Token:");
    gtk_label_set_xalign(GTK_LABEL(tok_lbl), 0.0f);
    GtkWidget *tok_e = gtk_password_entry_new();
    gtk_password_entry_set_show_peek_icon(GTK_PASSWORD_ENTRY(tok_e), TRUE);
    gtk_editable_set_text(GTK_EDITABLE(tok_e), cur_tok);

    GtkWidget *key_lbl = gtk_label_new("E2EE Passphrase (optional — encrypts entries & media before upload):");
    gtk_label_set_xalign(GTK_LABEL(key_lbl), 0.0f);
    GtkWidget *key_e = gtk_password_entry_new();
    gtk_password_entry_set_show_peek_icon(GTK_PASSWORD_ENTRY(key_e), TRUE);
    gtk_editable_set_text(GTK_EDITABLE(key_e), cur_key);

    GtkWidget *save_b = gtk_button_new_with_label("Save Settings");
    gtk_widget_add_css_class(save_b, "suggested-action");
    gtk_widget_set_halign(save_b, GTK_ALIGN_END);

    SyncSettingsCtx *ctx = g_new0(SyncSettingsCtx, 1);
    ctx->dialog = dlg;
    ctx->url_entry = url_e;
    ctx->tok_entry = tok_e;
    ctx->key_entry = key_e;
    g_signal_connect(save_b, "clicked", G_CALLBACK(on_sync_settings_save), ctx);

    gtk_box_append(GTK_BOX(box), url_lbl);
    gtk_box_append(GTK_BOX(box), url_e);
    gtk_box_append(GTK_BOX(box), tok_lbl);
    gtk_box_append(GTK_BOX(box), tok_e);
    gtk_box_append(GTK_BOX(box), key_lbl);
    gtk_box_append(GTK_BOX(box), key_e);
    gtk_box_append(GTK_BOX(box), save_b);
    gtk_window_set_child(GTK_WINDOW(dlg), box);

    g_free(cur_url); g_free(cur_tok); g_free(cur_key);
    gtk_window_present(GTK_WINDOW(dlg));
}

/* ---- Main window construction ---- */

static void on_activate(GtkApplication *app, gpointer user_data) {
    (void)user_data;

    /* Subtle custom CSS */
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css,
        ".entry-title { font-weight: 600; font-size: 14px; }"
        ".media-card { padding: 6px; border-radius: 8px; border: 1px solid alpha(currentColor, 0.15); }"
        ".diary-editor { font-size: 14px; padding: 10px; }");
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);

    g_app.window = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(g_app.window), "GooseDiary");
    gtk_window_set_default_size(GTK_WINDOW(g_app.window), 1040, 680);

    /* Header bar */
    GtkWidget *header = gtk_header_bar_new();
    GtkWidget *new_btn = gtk_button_new_with_label("+ New");
    gtk_widget_add_css_class(new_btn, "suggested-action");
    g_signal_connect(new_btn, "clicked", G_CALLBACK(on_new_clicked), NULL);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(header), new_btn);

    g_app.attach_btn = gtk_button_new_with_label("Attach…");
    g_signal_connect(g_app.attach_btn, "clicked", G_CALLBACK(on_attach_clicked), NULL);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(header), g_app.attach_btn);

    g_app.trash_toggle = gtk_toggle_button_new_with_label("Trash");
    g_signal_connect(g_app.trash_toggle, "toggled", G_CALLBACK(on_trash_toggled), NULL);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(header), g_app.trash_toggle);

    GtkWidget *sync_cfg_btn = gtk_button_new_from_icon_name("emblem-system-symbolic");
    gtk_widget_set_tooltip_text(sync_cfg_btn, "Sync Settings");
    g_signal_connect(sync_cfg_btn, "clicked", G_CALLBACK(on_sync_settings_clicked), NULL);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(header), sync_cfg_btn);

    GtkWidget *sync_btn = gtk_button_new_with_label("Sync");
    g_signal_connect(sync_btn, "clicked", G_CALLBACK(on_sync_clicked), NULL);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(header), sync_btn);

    gtk_window_set_titlebar(GTK_WINDOW(g_app.window), header);

    /* Root layout: paned + status bar */
    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_set_position(GTK_PANED(paned), 310);
    gtk_widget_set_vexpand(paned, TRUE);

    /* Left sidebar: Search + Timeline */
    GtkWidget *left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_top(left, 8);
    gtk_widget_set_margin_bottom(left, 8);
    gtk_widget_set_margin_start(left, 8);
    gtk_widget_set_margin_end(left, 6);

    g_app.search_entry = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(g_app.search_entry), "Search diary (FTS5)…");
    g_signal_connect(g_app.search_entry, "search-changed", G_CALLBACK(on_search_changed), NULL);
    gtk_box_append(GTK_BOX(left), g_app.search_entry);

    g_app.list_box = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(g_app.list_box), GTK_SELECTION_SINGLE);
    g_signal_connect(g_app.list_box, "row-selected", G_CALLBACK(on_row_selected), NULL);

    GtkWidget *list_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(list_scroll), g_app.list_box);
    gtk_widget_set_vexpand(list_scroll, TRUE);
    gtk_box_append(GTK_BOX(left), list_scroll);

    gtk_paned_set_start_child(GTK_PANED(paned), left);

    /* Right pane: Editor + Media gallery + Action bar */
    GtkWidget *right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(right, 10);
    gtk_widget_set_margin_bottom(right, 10);
    gtk_widget_set_margin_start(right, 10);
    gtk_widget_set_margin_end(right, 12);

    g_app.meta_label = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(g_app.meta_label), 0.0f);
    gtk_widget_add_css_class(g_app.meta_label, "dim-label");
    gtk_box_append(GTK_BOX(right), g_app.meta_label);

    g_app.title_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g_app.title_entry), "Entry title…");
    gtk_box_append(GTK_BOX(right), g_app.title_entry);

    GtkWidget *meta_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_app.mood_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g_app.mood_entry), "Mood (e.g. happy)");
    gtk_widget_set_size_request(g_app.mood_entry, 160, -1);

    g_app.tags_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g_app.tags_entry), "Tags (comma-separated, e.g. travel, family)");
    gtk_widget_set_hexpand(g_app.tags_entry, TRUE);

    gtk_box_append(GTK_BOX(meta_row), g_app.mood_entry);
    gtk_box_append(GTK_BOX(meta_row), g_app.tags_entry);
    gtk_box_append(GTK_BOX(right), meta_row);

    g_app.body_view = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(g_app.body_view), GTK_WRAP_WORD_CHAR);
    gtk_widget_add_css_class(g_app.body_view, "diary-editor");

    GtkWidget *body_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(body_scroll), g_app.body_view);
    gtk_widget_set_vexpand(body_scroll, TRUE);
    gtk_box_append(GTK_BOX(right), body_scroll);

    /* Attachments strip */
    g_app.media_flow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(g_app.media_flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(g_app.media_flow), 8);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(g_app.media_flow), 6);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(g_app.media_flow), 8);

    GtkWidget *media_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(media_scroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(media_scroll), g_app.media_flow);
    gtk_widget_set_size_request(media_scroll, -1, 170);

    g_app.media_frame = gtk_frame_new("Attachments (Pictures & Videos)");
    gtk_frame_set_child(GTK_FRAME(g_app.media_frame), media_scroll);
    gtk_widget_set_visible(g_app.media_frame, FALSE);
    gtk_box_append(GTK_BOX(right), g_app.media_frame);

    /* Action buttons */
    GtkWidget *act_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_app.delete_btn = gtk_button_new_with_label("Delete");
    gtk_widget_add_css_class(g_app.delete_btn, "destructive-action");
    g_signal_connect(g_app.delete_btn, "clicked", G_CALLBACK(on_delete_clicked), NULL);

    g_app.save_btn = gtk_button_new_with_label("Save");
    gtk_widget_add_css_class(g_app.save_btn, "suggested-action");
    g_signal_connect(g_app.save_btn, "clicked", G_CALLBACK(on_save_clicked), NULL);

    g_app.restore_btn = gtk_button_new_with_label("Restore");
    gtk_widget_add_css_class(g_app.restore_btn, "suggested-action");
    gtk_widget_set_visible(g_app.restore_btn, FALSE);
    g_signal_connect(g_app.restore_btn, "clicked", G_CALLBACK(on_restore_clicked), NULL);

    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);

    gtk_box_append(GTK_BOX(act_row), g_app.delete_btn);
    gtk_box_append(GTK_BOX(act_row), spacer);
    gtk_box_append(GTK_BOX(act_row), g_app.restore_btn);
    gtk_box_append(GTK_BOX(act_row), g_app.save_btn);
    gtk_box_append(GTK_BOX(right), act_row);

    gtk_paned_set_end_child(GTK_PANED(paned), right);
    gtk_box_append(GTK_BOX(root), paned);

    /* Status bar */
    g_app.status_label = gtk_label_new("Ready.");
    gtk_label_set_xalign(GTK_LABEL(g_app.status_label), 0.0f);
    gtk_widget_set_margin_top(g_app.status_label, 4);
    gtk_widget_set_margin_bottom(g_app.status_label, 4);
    gtk_widget_set_margin_start(g_app.status_label, 10);
    gtk_widget_add_css_class(g_app.status_label, "dim-label");
    gtk_box_append(GTK_BOX(root), g_app.status_label);

    gtk_window_set_child(GTK_WINDOW(g_app.window), root);
    refresh_timeline(0);
    gtk_window_present(GTK_WINDOW(g_app.window));
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc) {
            snprintf(g_init_dir, sizeof(g_init_dir), "%s", argv[i + 1]);
            i++;
        }
    }

    goose_init(argc, argv);
    if (!gui_init()) {
        fprintf(stderr, "error: %s\n", g_sync_msg[0] ? g_sync_msg : "failed to initialize diary database");
        goose_exit();
        return 1;
    }

    memset(&g_app, 0, sizeof(g_app));
    g_app.data_dir = g_strdup(g_resolved_dir);
    g_app.media_dir = g_strdup_printf("%s/media", g_app.data_dir);

    GtkApplication *app = gtk_application_new("io.github.markxyang.goosediary", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
    int status = g_application_run(G_APPLICATION(app), 0, NULL);
    g_object_unref(app);

    g_free(g_app.data_dir);
    g_free(g_app.media_dir);
    gui_close();
    goose_exit();
    return status;
}
