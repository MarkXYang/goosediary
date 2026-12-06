/*
 * Goose <-> GTK4 bridge header for goosediary-gui (Phase 3).
 * Included by `goose --include desktop-gui/gtk_glue.h` when compiling gui_main.goose.
 *
 * Because Goose forbids re-entering an `export fn` while a Goose->C call is on
 * the stack, gtk_host.c owns C `main()`, calls `goose_init()`, and invokes
 * exported Goose functions cleanly between C host calls.
 */

#ifndef GOOSEDIARY_GTK_GLUE_H
#define GOOSEDIARY_GTK_GLUE_H

#include <stdint.h>

extern void gd_gui_c_get_init_dir(gd_append_fn append, void *ctx);
extern void gd_gui_c_set_resolved_dir(const char *dir, int64_t len);
extern void gd_gui_c_set_sync_msg(const char *msg, int64_t len);

#ifndef GD_GTK_HOST_IMPLEMENTATION
static void gd_gui_get_init_dir(gs_rref out) {
    gd_gui_c_get_init_dir(gd_gs_append_cb, &out);
}

static void gd_gui_set_resolved_dir(sl_u8 dir) {
    gd_gui_c_set_resolved_dir((const char *)dir.data, dir.len);
}

static void gd_gui_set_sync_msg(sl_u8 msg) {
    gd_gui_c_set_sync_msg((const char *)msg.data, msg.len);
}
#endif /* GD_GTK_HOST_IMPLEMENTATION */

#endif /* GOOSEDIARY_GTK_GLUE_H */
