// goosediary - Phase 3 Desktop GUI core exports (hosted by C main() in desktop-gui/gtk_host.c)

import std;
import os;
import json;
import core.diary;

extern fn gd_gui_get_init_dir(out: u8[>..]&);
extern fn gd_gui_set_resolved_dir(dir: const u8[:]);
extern fn gd_gui_set_sync_msg(msg: const u8[:]);

var g_data_dir: u8[>..] = [];

export fn gui_init() -> i32 {
    g_data_dir.clear();
    gd_gui_get_init_dir(g_data_dir);
    if g_data_dir.len == 0 {
        g_data_dir = diary::default_data_dir();
    }
    gd_gui_set_resolved_dir(g_data_dir);
    if !diary::open(g_data_dir) {
        gd_gui_set_sync_msg(diary::last_error());
        return 0;
    }
    return 1;
}

export fn gui_do_sync(full_sync: i32) -> i32 {
    var summary: u8[>..] = [];
    var err: u8[>..] = [];
    let ok = diary::sync_now(g_data_dir, "", "", full_sync != 0, summary, err);
    if !ok {
        gd_gui_set_sync_msg(err);
        return 0;
    }
    var doc: json::Node[>..] = [];
    var dec: u8[>..] = [];
    let root, _ = json::parse(summary, doc, dec);
    var msg: u8[>..] = [];
    if root {
        let pe, _ = json::as_i64(json::member(root, "pushed_entries"));
        let um, _ = json::as_i64(json::member(root, "uploaded_media"));
        let le, _ = json::as_i64(json::member(root, "pulled_entries"));
        let dm, _ = json::as_i64(json::member(root, "downloaded_media"));
        format(msg, "Synced: pushed ", pe, " entries / ", um, " media; pulled ", le, " entries / ", dm, " media");
    } else {
        msg.append("Sync complete.");
    }
    gd_gui_set_sync_msg(msg);
    return 1;
}

export fn gui_close() {
    diary::close();
}
