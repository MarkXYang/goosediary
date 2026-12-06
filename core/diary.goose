// goosediary/core/diary.goose
// Shared core diary engine written in Goose.
// Wraps the SQLite3 + media C shim and exposes clean Goose functions
// used by the Desktop CLI (Phase 1) and future Desktop GUI / Android JNI (Phases 3-4).

namespace diary;

import std;
import os;

// ---- C shim bindings (from core/c_shims/diary_shim.h) ----
extern fn gd_last_error(out: u8[>..]&);
extern fn gd_ensure_dir(path: const u8[:]) -> bool;
extern fn gd_db_open(path: const u8[:]) -> bool;
extern fn gd_db_close();
extern fn gd_entry_create(title: const u8[:], body: const u8[:], mood: const u8[:], tags_csv: const u8[:]) -> i64;
extern fn gd_entry_update(id: i64, title: const u8[:], body: const u8[:], mood: const u8[:], tags_csv: const u8[:], update_tags: bool) -> bool;
extern fn gd_entry_delete(id: i64, hard: bool) -> bool;
extern fn gd_entry_get_json(id: i64, out: u8[>..]&) -> bool;
extern fn gd_entry_list_json(tag_filter: const u8[:], limit: i64, include_deleted: bool, out: u8[>..]&) -> bool;
extern fn gd_entry_search_json(query: const u8[:], limit: i64, out: u8[>..]&) -> bool;
extern fn gd_media_attach(entry_id: i64, src_path: const u8[:], media_dir: const u8[:], out: u8[>..]&) -> bool;
extern fn gd_media_list_json(entry_id: i64, out: u8[>..]&) -> bool;
extern fn gd_media_get_path(att_id: i64, base_dir: const u8[:], out: u8[>..]&) -> bool;
extern fn gd_media_delete(att_id: i64, hard: bool) -> bool;
extern fn gd_stats_json(db_path: const u8[:], out: u8[>..]&) -> bool;
extern fn gd_format_time(epoch_sec: i64, out: u8[>..]&);
extern fn gd_open_with_os(path: const u8[:]) -> bool;
extern fn gd_edit_in_editor(initial: const u8[:], out: u8[>..]&) -> bool;

// ---- Storage paths ----

// Resolves base data directory: GOOSEDIARY_DIR env var, or ~/.goosediary
fn default_data_dir() -> u8[>..] {
    var dir: u8[>..] = [];
    if env("GOOSEDIARY_DIR", dir) && dir.len > 0 {
        return dir;
    }
    dir.clear();
    if env("HOME", dir) && dir.len > 0 {
        dir.append("/.goosediary");
        return dir;
    }
    dir.clear();
    dir.append(".goosediary");
    return dir;
}

fn db_path_for(data_dir: const u8[:]) -> u8[>..] {
    var p: u8[>..] = [];
    p.append(data_dir);
    p.append("/diary.db");
    return p;
}

fn media_dir_for(data_dir: const u8[:]) -> u8[>..] {
    var p: u8[>..] = [];
    p.append(data_dir);
    p.append("/media");
    return p;
}

// ---- Lifecycle ----

fn last_error() -> u8[>..] {
    var e: u8[>..] = [];
    gd_last_error(e);
    return e;
}

fn open(data_dir: const u8[:]) -> bool {
    if !gd_ensure_dir(data_dir) {
        return false;
    }
    let mdir = media_dir_for(data_dir);
    if !gd_ensure_dir(mdir) {
        return false;
    }
    let dbp = db_path_for(data_dir);
    return gd_db_open(dbp);
}

fn close() {
    gd_db_close();
}

// ---- Entry operations ----

fn create_entry(title: const u8[:], body: const u8[:], mood: const u8[:], tags_csv: const u8[:]) -> i64 {
    return gd_entry_create(title, body, mood, tags_csv);
}

fn update_entry(id: i64, title: const u8[:], body: const u8[:], mood: const u8[:], tags_csv: const u8[:], update_tags: bool) -> bool {
    return gd_entry_update(id, title, body, mood, tags_csv, update_tags);
}

fn delete_entry(id: i64, hard: bool) -> bool {
    return gd_entry_delete(id, hard);
}

fn get_entry_json(id: i64, out: u8[>..]&) -> bool {
    return gd_entry_get_json(id, out);
}

fn list_entries_json(tag_filter: const u8[:], limit: i64, include_deleted: bool, out: u8[>..]&) -> bool {
    return gd_entry_list_json(tag_filter, limit, include_deleted, out);
}

fn search_entries_json(query: const u8[:], limit: i64, out: u8[>..]&) -> bool {
    return gd_entry_search_json(query, limit, out);
}

// ---- Media / Attachment operations (pictures & videos) ----

fn attach_media(entry_id: i64, src_path: const u8[:], data_dir: const u8[:], out_json: u8[>..]&) -> bool {
    let mdir = media_dir_for(data_dir);
    return gd_media_attach(entry_id, src_path, mdir, out_json);
}

fn list_media_json(entry_id: i64, out: u8[>..]&) -> bool {
    return gd_media_list_json(entry_id, out);
}

fn get_media_path(att_id: i64, data_dir: const u8[:], out: u8[>..]&) -> bool {
    return gd_media_get_path(att_id, data_dir, out);
}

fn delete_media(att_id: i64, hard: bool) -> bool {
    return gd_media_delete(att_id, hard);
}

// ---- Stats & Utilities ----

fn stats_json(data_dir: const u8[:], out: u8[>..]&) -> bool {
    let dbp = db_path_for(data_dir);
    return gd_stats_json(dbp, out);
}

fn format_time(epoch_sec: i64) -> u8[>..] {
    var out: u8[>..] = [];
    gd_format_time(epoch_sec, out);
    return out;
}

fn open_file(path: const u8[:]) -> bool {
    return gd_open_with_os(path);
}

fn edit_text(initial: const u8[:], out: u8[>..]&) -> bool {
    return gd_edit_in_editor(initial, out);
}

fn format_bytes(bytes: i64) -> u8[>..] {
    var out: u8[>..] = [];
    if bytes < 1024 {
        format(out, bytes, " B");
    } else if bytes < 1024 * 1024 {
        let kb = bytes / 1024.0;
        format_flt(out, kb, 1);
        out.append(" KB");
    } else if bytes < 1024 * 1024 * 1024 {
        let mb = bytes / (1024.0 * 1024.0);
        format_flt(out, mb, 1);
        out.append(" MB");
    } else {
        let gb = bytes / (1024.0 * 1024.0 * 1024.0);
        format_flt(out, gb, 2);
        out.append(" GB");
    }
    return out;
}
