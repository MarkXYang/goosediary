/*
 * Goose <-> GTK4 bridge header for goosediary-gui (Phase 3).
 * Included by `goose --include desktop-gui/gtk_glue.h` when compiling gui_main.goose.
 */

#ifndef GOOSEDIARY_GTK_GLUE_H
#define GOOSEDIARY_GTK_GLUE_H

#include <stdint.h>

typedef int (*gd_gui_sync_fn)(int full_sync, char *msg_buf, int msg_buf_sz);

extern int gd_gtk_host_run(const char *data_dir, int64_t data_dir_len, gd_gui_sync_fn sync_fn);

#ifndef GD_GTK_HOST_IMPLEMENTATION
/* Exported Goose function in gui_main.goose */
extern gs_i32 gui_do_sync(gs_i32 full_sync);

static char g_gui_sync_msg[1024] = {0};

static void gd_gui_set_sync_msg(sl_u8 msg) {
    int64_t n = msg.len;
    if (n >= (int64_t)sizeof(g_gui_sync_msg)) n = (int64_t)sizeof(g_gui_sync_msg) - 1;
    if (n > 0) {
        for (int64_t i = 0; i < n; i++) g_gui_sync_msg[i] = (char)msg.data[i];
    }
    g_gui_sync_msg[n] = '\0';
}

static int gd_gui_sync_trampoline(int full_sync, char *msg_buf, int msg_buf_sz) {
    g_gui_sync_msg[0] = '\0';
    int ok = (int)gui_do_sync((gs_i32)full_sync);
    if (msg_buf && msg_buf_sz > 0) {
        int i = 0;
        while (i < msg_buf_sz - 1 && g_gui_sync_msg[i] != '\0') {
            msg_buf[i] = g_gui_sync_msg[i];
            i++;
        }
        msg_buf[i] = '\0';
    }
    return ok;
}

static int32_t gd_gtk_start(sl_u8 data_dir) {
    return (int32_t)gd_gtk_host_run((const char *)data_dir.data, data_dir.len, gd_gui_sync_trampoline);
}
#endif /* GD_GTK_HOST_IMPLEMENTATION */

#endif /* GOOSEDIARY_GTK_GLUE_H */
