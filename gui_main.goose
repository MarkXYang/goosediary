// goosediary - Phase 3 Desktop GUI entry point (Goose + GTK4)

import std;
import os;
import json;
import core.diary;

extern fn gd_gtk_start(data_dir: const u8[:]) -> i32;
extern fn gd_gui_set_sync_msg(msg: const u8[:]);

var g_data_dir: u8[>..] = [];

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
        let pa, _ = json::as_i64(json::member(root, "pushed_attachments"));
        let um, _ = json::as_i64(json::member(root, "uploaded_media"));
        let le, _ = json::as_i64(json::member(root, "pulled_entries"));
        let la, _ = json::as_i64(json::member(root, "pulled_attachments"));
        let dm, _ = json::as_i64(json::member(root, "downloaded_media"));
        format(msg, "Synced: pushed ", pe, " entries / ", um, " media; pulled ", le, " entries / ", dm, " media");
        let _ = pa;
        let _ = la;
    } else {
        msg.append("Sync complete.");
    }
    gd_gui_set_sync_msg(msg);
    return 1;
}

fn main() {
    let argv = args();
    g_data_dir = diary::default_data_dir();

    var i = 1;
    while i < argv.len {
        if argv[i] == "--dir" && i + 1 < argv.len {
            g_data_dir.clear();
            g_data_dir.append(argv[i + 1]);
            i += 2;
        } else {
            i += 1;
        }
    }

    if !diary::open(g_data_dir) {
        write_stderr("error: ");
        write_stderr(diary::last_error());
        write_stderr("\n");
        abort("failed to open diary database");
    }

    let _ = gd_gtk_start(g_data_dir);
    diary::close();
}
