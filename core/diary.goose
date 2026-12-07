// goosediary/core/diary.goose
// Shared core diary engine written in Goose.
// Wraps the SQLite3 + media C shim and exposes clean Goose functions
// used by the Desktop CLI (Phase 1) and future Desktop GUI / Android JNI (Phases 3-4).

namespace diary;

import std;
import os;
import json;

// ---- C shim bindings (from core/c_shims/diary_shim.h) ----
extern fn gd_last_error(out: u8[>..]&);
extern fn gd_ensure_dir(path: const u8[:]) -> bool;
extern fn gd_db_open(path: const u8[:]) -> bool;
extern fn gd_db_close();
extern fn gd_entry_create(title: const u8[:], body: const u8[:], mood: const u8[:], tags_csv: const u8[:]) -> i64;
extern fn gd_entry_update(id: i64, title: const u8[:], body: const u8[:], mood: const u8[:], tags_csv: const u8[:], update_tags: bool) -> bool;
extern fn gd_entry_delete(id: i64, hard: bool) -> bool;
extern fn gd_entry_restore(id: i64) -> bool;
extern fn gd_entry_list_trash_json(limit: i64, out: u8[>..]&) -> bool;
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

fn restore_entry(id: i64) -> bool {
    return gd_entry_restore(id);
}

fn list_trash_json(limit: i64, out: u8[>..]&) -> bool {
    return gd_entry_list_trash_json(limit, out);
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

// ---- Phase 2 & 5: Sync, E2EE & HTTP bindings ----
extern fn gd_sync_set_config(url: const u8[:], token: const u8[:], set_token: bool) -> bool;
extern fn gd_sync_set_enc_key(key: const u8[:]) -> bool;
extern fn gd_e2ee_decrypt_str(enc: const u8[:], pass: const u8[:], out: u8[>..]&) -> bool;
extern fn gd_sync_set_last_sync(epoch: i64) -> bool;
extern fn gd_sync_get_config_json(out: u8[>..]&) -> bool;
extern fn gd_sync_export_json(since: i64, enc_key: const u8[:], out: u8[>..]&) -> bool;
extern fn gd_sync_upsert_entry(
    uuid: const u8[:], title: const u8[:], body: const u8[:], mood: const u8[:],
    tags_csv: const u8[:], created_at: i64, updated_at: i64, deleted_at: i64, is_deleted: bool
) -> bool;
extern fn gd_sync_upsert_attachment(
    uuid: const u8[:], entry_uuid: const u8[:], kind: const u8[:], mime: const u8[:],
    orig_name: const u8[:], sha256: const u8[:], storage_rel: const u8[:], size_bytes: i64,
    cloud_key: const u8[:], created_at: i64, deleted_at: i64, is_deleted: bool
) -> bool;
extern fn gd_http_get(url: const u8[:], token: const u8[:], out: u8[>..]&) -> i64;
extern fn gd_http_post_json(url: const u8[:], token: const u8[:], body: const u8[:], out: u8[>..]&) -> i64;
extern fn gd_http_head(url: const u8[:], token: const u8[:]) -> i64;
extern fn gd_http_upload_file(url: const u8[:], token: const u8[:], file_path: const u8[:], enc_key: const u8[:], out: u8[>..]&) -> i64;
extern fn gd_http_download_file(url: const u8[:], token: const u8[:], dst_path: const u8[:], enc_key: const u8[:]) -> i64;

fn sync_set_config(url: const u8[:], token: const u8[:], set_token: bool) -> bool {
    return gd_sync_set_config(url, token, set_token);
}

fn sync_set_enc_key(key: const u8[:]) -> bool {
    return gd_sync_set_enc_key(key);
}

fn sync_config_json(out: u8[>..]&) -> bool {
    return gd_sync_get_config_json(out);
}

fn j_get_str(obj: json::Node?, key: const u8[:]) -> const u8[:] {
    let s, ok = json::as_string(json::member(obj, key));
    if ok { return s; }
    return "";
}

fn j_get_i64(obj: json::Node?, key: const u8[:]) -> i64 {
    let v, ok = json::as_i64(json::member(obj, key));
    if ok { return v; }
    return 0;
}

fn ext_of_rel(rel: const u8[:]) -> const u8[:] {
    var i = rel.len - 1;
    while i >= 0 {
        if rel[i] == '.' && i + 1 < rel.len {
            return rel[i + 1..];
        }
        if rel[i] == '/' { break; }
        i--;
    }
    return "bin";
}

// Performs bidirectional sync (upload missing media -> push metadata -> pull metadata -> download missing media).
fn sync_now(
    data_dir: const u8[:],
    url_override: const u8[:],
    token_override: const u8[:],
    full_sync: bool,
    out_summary_json: u8[>..]&,
    out_err: u8[>..]&
) -> bool {
    var cfg_raw: u8[>..] = [];
    if !gd_sync_get_config_json(cfg_raw) {
        out_err.append("failed to read sync config");
        return false;
    }
    var cfg_doc: json::Node[>..] = [];
    var cfg_dec: u8[>..] = [];
    let cfg, cerr = json::parse(cfg_raw, cfg_doc, cfg_dec);
    guard cfg else {
        out_err.append(cerr);
        return false;
    }

    var remote_url: u8[>..] = [];
    if url_override.len > 0 {
        remote_url.append(url_override);
    } else if env("GOOSEDIARY_SYNC_URL", remote_url) && remote_url.len > 0 {
    } else {
        remote_url.clear();
        remote_url.append(j_get_str(cfg, "remote_url"));
    }
    while remote_url.len > 0 && remote_url[remote_url.len - 1] == '/' {
        remote_url.pop();
    }
    if remote_url.len == 0 {
        out_err.append("no sync server configured (run: goosediary sync config --url http://host:8080 --token ...)");
        return false;
    }

    var token: u8[>..] = [];
    if token_override.len > 0 {
        token.append(token_override);
    } else if env("GOOSEDIARY_SYNC_TOKEN", token) && token.len > 0 {
    } else {
        token.clear();
        token.append(j_get_str(cfg, "auth_token"));
    }

    var enc_key: u8[>..] = [];
    if env("GOOSEDIARY_SYNC_KEY", enc_key) && enc_key.len > 0 {
    } else {
        enc_key.clear();
        enc_key.append(j_get_str(cfg, "enc_key"));
    }

    let last_sync = if full_sync { 0 } else { j_get_i64(cfg, "last_sync_at") };

    // 1. Export local changes since last_sync (encrypted if enc_key is set)
    var export_raw: u8[>..] = [];
    if !gd_sync_export_json(last_sync, enc_key, export_raw) {
        out_err.append("failed to export local changes");
        return false;
    }

    // 2. Upload any missing local media blobs to server
    var uploaded_media: i64 = 0;
    {
        var exp_doc: json::Node[>..] = [];
        var exp_dec: u8[>..] = [];
        let exp_root, _ = json::parse(export_raw, exp_doc, exp_dec);
        let atts = json::member(exp_root, "attachments");
        if atts {
            var a = atts.first;
            while a {
                let del_node = json::member(a, "deleted_at");
                let _, has_del = json::as_i64(del_node);
                if !has_del {
                    let sha = j_get_str(a, "sha256");
                    let rel = j_get_str(a, "storage_rel");
                    var local_path: u8[>..] = [];
                    local_path.append(data_dir);
                    local_path.push('/');
                    local_path.append(rel);

                    if sha.len == 64 && file_exists(local_path) {
                        var head_url: u8[>..] = [];
                        head_url.append(remote_url);
                        head_url.append("/api/v1/media/");
                        head_url.append(sha);
                        let hcode = gd_http_head(head_url, token);
                        if hcode == 404 {
                            var put_url: u8[>..] = [];
                            put_url.append(head_url);
                            put_url.append("?ext=");
                            put_url.append(ext_of_rel(rel));
                            var up_resp: u8[>..] = [];
                            let ucode = gd_http_upload_file(put_url, token, local_path, enc_key, up_resp);
                            if ucode != 200 {
                                format(out_err, "media upload failed (HTTP ", ucode, "): ", up_resp);
                                return false;
                            }
                            uploaded_media++;
                        } else if hcode != 200 {
                            format(out_err, "media check failed (HTTP ", hcode, ")");
                            return false;
                        }
                    }
                }
                a .= a.next;
            }
        }
    }

    // 3. Push metadata JSON
    var push_url: u8[>..] = [];
    push_url.append(remote_url);
    push_url.append("/api/v1/sync/push");
    var push_resp: u8[>..] = [];
    let pcode = gd_http_post_json(push_url, token, export_raw, push_resp);
    if pcode != 200 {
        format(out_err, "sync push failed (HTTP ", pcode, "): ", push_resp);
        return false;
    }

    var pushed_entries: i64 = 0;
    var pushed_attachments: i64 = 0;
    {
        var pdoc: json::Node[>..] = [];
        var pdec: u8[>..] = [];
        let proot, _ = json::parse(push_resp, pdoc, pdec);
        if proot {
            pushed_entries = j_get_i64(proot, "applied_entries");
            pushed_attachments = j_get_i64(proot, "applied_attachments");
        }
    }

    // 4. Pull remote changes since last_sync
    var pull_url: u8[>..] = [];
    format(pull_url, remote_url, "/api/v1/sync/pull?since=", last_sync);
    var pull_resp: u8[>..] = [];
    let gcode = gd_http_get(pull_url, token, pull_resp);
    if gcode != 200 {
        format(out_err, "sync pull failed (HTTP ", gcode, "): ", pull_resp);
        return false;
    }

    var pull_doc: json::Node[>..] = [];
    var pull_dec: u8[>..] = [];
    let pull_root, perr = json::parse(pull_resp, pull_doc, pull_dec);
    guard pull_root else {
        out_err.append(perr);
        return false;
    }

    let server_time = j_get_i64(pull_root, "server_time");
    var pulled_entries: i64 = 0;
    var pulled_attachments: i64 = 0;
    var downloaded_media: i64 = 0;

    // Apply pulled entries (decrypting GDE1 payloads when present)
    let pentries = json::member(pull_root, "entries");
    if pentries {
        var e = pentries.first;
        while e {
            let uuid = j_get_str(e, "uuid");
            let raw_title = j_get_str(e, "title");
            let created = j_get_i64(e, "created_at");
            let updated = j_get_i64(e, "updated_at");
            let del_at, is_del = json::as_i64(json::member(e, "deleted_at"));

            if raw_title.len >= 5 && raw_title[0..5] == "GDE1:" {
                var plain_json: u8[>..] = [];
                if !gd_e2ee_decrypt_str(raw_title, enc_key, plain_json) {
                    out_err.append(last_error());
                    return false;
                }
                var edoc: json::Node[>..] = [];
                var edec: u8[>..] = [];
                let eroot, eerr = json::parse(plain_json, edoc, edec);
                guard eroot else {
                    out_err.append(eerr);
                    return false;
                }
                let title = j_get_str(eroot, "title");
                let body = j_get_str(eroot, "body");
                let mood = j_get_str(eroot, "mood");
                var tags_csv: u8[>..] = [];
                let tnode = json::member(eroot, "tags");
                if tnode {
                    var tc = tnode.first;
                    while tc {
                        let ts, tok = json::as_string(tc);
                        if tok {
                            if tags_csv.len > 0 { tags_csv.push(','); }
                            tags_csv.append(ts);
                        }
                        tc .= tc.next;
                    }
                }
                if gd_sync_upsert_entry(uuid, title, body, mood, tags_csv, created, updated, del_at, is_del) {
                    pulled_entries++;
                }
            } else {
                let body = j_get_str(e, "body");
                let mood = j_get_str(e, "mood");
                var tags_csv: u8[>..] = [];
                let tnode = json::member(e, "tags");
                if tnode {
                    var tc = tnode.first;
                    while tc {
                        let ts, tok = json::as_string(tc);
                        if tok {
                            if tags_csv.len > 0 { tags_csv.push(','); }
                            tags_csv.append(ts);
                        }
                        tc .= tc.next;
                    }
                }
                if gd_sync_upsert_entry(uuid, raw_title, body, mood, tags_csv, created, updated, del_at, is_del) {
                    pulled_entries++;
                }
            }
            e .= e.next;
        }
    }

    // Apply pulled attachments & download missing media files
    let patts = json::member(pull_root, "attachments");
    if patts {
        var a = patts.first;
        while a {
            let uuid = j_get_str(a, "uuid");
            let entry_uuid = j_get_str(a, "entry_uuid");
            let kind = j_get_str(a, "kind");
            let mime = j_get_str(a, "mime_type");
            let orig = j_get_str(a, "original_name");
            let sha = j_get_str(a, "sha256");
            let rel = j_get_str(a, "storage_rel");
            let sz = j_get_i64(a, "size_bytes");
            let ckey = j_get_str(a, "cloud_key");
            let created = j_get_i64(a, "created_at");
            let del_at, is_del = json::as_i64(json::member(a, "deleted_at"));

            if gd_sync_upsert_attachment(uuid, entry_uuid, kind, mime, orig, sha, rel, sz, ckey, created, del_at, is_del) {
                pulled_attachments++;
            }

            if !is_del && sha.len == 64 && rel.len > 0 {
                var dst: u8[>..] = [];
                dst.append(data_dir);
                dst.push('/');
                dst.append(rel);
                if !file_exists(dst) {
                    var dl_url: u8[>..] = [];
                    dl_url.append(remote_url);
                    dl_url.append("/api/v1/media/");
                    dl_url.append(sha);
                    let dcode = gd_http_download_file(dl_url, token, dst, enc_key);
                    if dcode == -2 {
                        out_err.append(last_error());
                        return false;
                    }
                    if dcode == 200 {
                        downloaded_media++;
                    }
                }
            }
            a .= a.next;
        }
    }

    if server_time > 0 {
        gd_sync_set_last_sync(server_time);
    }

    format(out_summary_json,
        "{\"ok\":true,\"server_time\":", server_time,
        ",\"pushed_entries\":", pushed_entries,
        ",\"pushed_attachments\":", pushed_attachments,
        ",\"uploaded_media\":", uploaded_media,
        ",\"pulled_entries\":", pulled_entries,
        ",\"pulled_attachments\":", pulled_attachments,
        ",\"downloaded_media\":", downloaded_media, "}");
    return true;
}
