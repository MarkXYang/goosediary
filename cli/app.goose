// goosediary/cli/app.goose
// Phase 1 Desktop CLI for goosediary (Goose + SQLite3 FTS5 + picture/video attachments).

namespace app;

import std;
import os;
import json;
import core.diary;

// ---- JSON field helpers ----

fn j_str(obj: json::Node?, key: const u8[:]) -> const u8[:] {
    let s, ok = json::as_string(json::member(obj, key));
    if ok { return s; }
    return "";
}

fn j_i64(obj: json::Node?, key: const u8[:]) -> i64 {
    let v, ok = json::as_i64(json::member(obj, key));
    if ok { return v; }
    return 0;
}

fn j_bool(obj: json::Node?, key: const u8[:]) -> bool {
    let v, ok = json::as_bool(json::member(obj, key));
    if ok { return v; }
    return false;
}

fn format_tags_list(obj: json::Node?) -> u8[>..] {
    var out: u8[>..] = [];
    let tags = json::member(obj, "tags");
    guard tags else { return out; }
    var c = tags.first;
    var first = true;
    while c {
        let s, ok = json::as_string(c);
        if ok {
            if !first { out.append(", "); }
            first = false;
            out.append("#");
            out.append(s);
        }
        c .= c.next;
    }
    return out;
}

fn die(msg: const u8[:]) {
    write_stderr("error: ");
    write_stderr(msg);
    write_stderr("\n");
    abort(msg);
}

fn print_err(msg: const u8[:]) {
    write_stderr("error: ");
    write_stderr(msg);
    write_stderr("\n");
}

fn print_help() {
    print("goosediary - Personal Diary CLI (Goose + SQLite3 + Media)");
    print("");
    print("Usage:");
    print("  goosediary [global-options] <command> [args...]");
    print("");
    print("Global options:");
    print("  --dir <path>            Data directory (default: $GOOSEDIARY_DIR or ~/.goosediary)");
    print("  --json                  Output raw JSON where supported");
    print("");
    print("Commands:");
    print("  add [options]           Create a new diary entry");
    print("      -t, --title <text>    Entry title");
    print("      -m, --message <text>  Entry body (omit to read interactively or use --editor)");
    print("      --mood <text>         Optional mood (e.g. happy, calm, tired)");
    print("      --tag <tag>           Tag (repeatable or comma-separated)");
    print("      --attach <file>       Attach picture/video/file (repeatable)");
    print("      --editor              Compose body in $EDITOR");
    print("  list [options]          List diary entries");
    print("      --tag <tag>           Filter by tag");
    print("      --limit <n>           Max entries (default: 20)");
    print("      --all                 Include soft-deleted entries");
    print("  view <id>               View a full entry with tags and attachments");
    print("  search <query>          Full-text search (SQLite FTS5) across title, body, tags");
    print("      --limit <n>           Max results (default: 20)");
    print("  edit <id> [options]     Edit an existing entry");
    print("      -t, --title <text>    New title");
    print("      -m, --message <text>  New body");
    print("      --mood <text>         New mood");
    print("      --tag <tags>          Replace tags (comma-separated)");
    print("      --editor              Edit body in $EDITOR");
    print("  delete <id> [--hard]    Delete an entry (soft-delete tombstone by default)");
    print("  trash [--limit <n>]     List soft-deleted entries in the Trash bin");
    print("  restore <id>            Restore a soft-deleted entry from Trash");
    print("  attach <id> <file>...   Attach picture(s)/video(s)/file(s) to an entry");
    print("  media [entry_id]        List attached pictures & videos");
    print("  open <attachment_id>    Open an attached picture/video with OS viewer");
    print("  rm-media <att_id>       Remove an attachment (--hard for permanent)");
    print("  export <id>             Export an entry as Markdown to stdout");
    print("  stats                   Show diary database and media statistics");
    print("  sync [subcmd]           Sync entries & media with cloud / private cloud");
    print("      sync config --url <url> [--token <secret>] [--key <e2ee-passphrase>]");
    print("      sync status");
    print("      sync [now] [--url <url>] [--token <secret>] [--full]");
    print("  help                    Show this help message");
}

// ---- Formatting / display ----

fn print_entry_list(raw_json: const u8[:], as_json: bool) {
    if as_json {
        print(raw_json);
        return;
    }
    var doc: json::Node[>..] = [];
    var decoded: u8[>..] = [];
    let root, err = json::parse(raw_json, doc, decoded);
    guard root else {
        print_err(err);
        return;
    }

    var count = 0;
    var c = root.first;
    while c {
        let id = j_i64(c, "id");
        let title = j_str(c, "title");
        let mood = j_str(c, "mood");
        let created = j_i64(c, "created_at");
        let deleted = j_bool(c, "deleted");
        let acnt = j_i64(c, "attachment_count");
        let ts = diary::format_time(created);
        let tags = format_tags_list(c);

        var line: u8[>..] = [];
        format(line, "[", id, "] ", ts);
        if deleted { line.append(" [DELETED]"); }
        line.append("  ");
        if title.len > 0 { line.append(title); } else { line.append("(untitled)"); }
        if mood.len > 0 {
            line.append("  (");
            line.append(mood);
            line.append(")");
        }
        if tags.len > 0 {
            line.append("  ");
            line.append(tags);
        }
        if acnt > 0 {
            format(line, "  [media: ", acnt, "]");
        }
        print(line);
        count++;
        c .= c.next;
    }
    if count == 0 {
        print("No entries found.");
    }
}

fn print_entry_detail(raw_json: const u8[:], as_json: bool) {
    if as_json {
        print(raw_json);
        return;
    }
    var doc: json::Node[>..] = [];
    var decoded: u8[>..] = [];
    let root, err = json::parse(raw_json, doc, decoded);
    guard root else {
        print_err(err);
        return;
    }

    let id = j_i64(root, "id");
    let uuid = j_str(root, "uuid");
    let title = j_str(root, "title");
    let body = j_str(root, "body");
    let mood = j_str(root, "mood");
    let created = j_i64(root, "created_at");
    let updated = j_i64(root, "updated_at");
    let deleted = j_bool(root, "deleted");
    let tags = format_tags_list(root);

    print("============================================================");
    var hdr: u8[>..] = [];
    format(hdr, "#", id, "  ");
    if title.len > 0 { hdr.append(title); } else { hdr.append("(untitled)"); }
    if deleted { hdr.append("  [DELETED]"); }
    print(hdr);
    print("------------------------------------------------------------");
    print("UUID:    ", uuid);
    print("Created: ", diary::format_time(created));
    if updated != created {
        print("Updated: ", diary::format_time(updated));
    }
    if mood.len > 0 { print("Mood:    ", mood); }
    if tags.len > 0 { print("Tags:    ", tags); }
    print("------------------------------------------------------------");
    print(body);

    let atts = json::member(root, "attachments");
    if atts && atts.first {
        print("------------------------------------------------------------");
        print("Attachments:");
        var a = atts.first;
        while a {
            let aid = j_i64(a, "id");
            let kind = j_str(a, "kind");
            let name = j_str(a, "original_name");
            let mime = j_str(a, "mime_type");
            let sz = j_i64(a, "size_bytes");
            let rel = j_str(a, "storage_rel");
            print("  [", aid, "] (", kind, ") ", name, " - ", diary::format_bytes(sz), " [", mime, "] -> ", rel);
            a .= a.next;
        }
    }
    print("============================================================");
}

fn print_entry_markdown(raw_json: const u8[:]) {
    var doc: json::Node[>..] = [];
    var decoded: u8[>..] = [];
    let root, err = json::parse(raw_json, doc, decoded);
    guard root else {
        print_err(err);
        return;
    }
    let title = j_str(root, "title");
    let body = j_str(root, "body");
    let mood = j_str(root, "mood");
    let created = j_i64(root, "created_at");
    let tags = format_tags_list(root);

    if title.len > 0 { print("# ", title); } else { print("# (untitled)"); }
    print("");
    print("- **Date:** ", diary::format_time(created));
    if mood.len > 0 { print("- **Mood:** ", mood); }
    if tags.len > 0 { print("- **Tags:** ", tags); }
    print("");
    print(body);

    let atts = json::member(root, "attachments");
    if atts && atts.first {
        print("");
        print("## Attachments");
        print("");
        var a = atts.first;
        while a {
            let kind = j_str(a, "kind");
            let name = j_str(a, "original_name");
            let rel = j_str(a, "storage_rel");
            if kind == "image" {
                print("![", name, "](", rel, ")");
            } else {
                print("- [", name, "](", rel, ") (", kind, ")");
            }
            a .= a.next;
        }
    }
}

fn print_media_list(raw_json: const u8[:], as_json: bool) {
    if as_json {
        print(raw_json);
        return;
    }
    var doc: json::Node[>..] = [];
    var decoded: u8[>..] = [];
    let root, err = json::parse(raw_json, doc, decoded);
    guard root else {
        print_err(err);
        return;
    }
    var count = 0;
    var a = root.first;
    while a {
        let aid = j_i64(a, "id");
        let eid = j_i64(a, "entry_id");
        let kind = j_str(a, "kind");
        let name = j_str(a, "original_name");
        let sz = j_i64(a, "size_bytes");
        let sha = j_str(a, "sha256");
        let short_sha = if sha.len > 12 { sha[..12] } else { sha };
        print("[", aid, "] entry #", eid, "  (", kind, ")  ", name, "  ", diary::format_bytes(sz), "  sha256:", short_sha);
        count++;
        a .= a.next;
    }
    if count == 0 {
        print("No attachments found.");
    }
}

fn print_stats(raw_json: const u8[:], data_dir: const u8[:], as_json: bool) {
    if as_json {
        print(raw_json);
        return;
    }
    var doc: json::Node[>..] = [];
    var decoded: u8[>..] = [];
    let root, err = json::parse(raw_json, doc, decoded);
    guard root else {
        print_err(err);
        return;
    }
    print("goosediary stats (", data_dir, ")");
    print("  Entries:         ", j_i64(root, "entries"), " (deleted tombstones: ", j_i64(root, "deleted_entries"), ")");
    print("  Tags:            ", j_i64(root, "tags"));
    print("  Attachments:     ", j_i64(root, "attachments"), " (images: ", j_i64(root, "images"), ", videos: ", j_i64(root, "videos"), ")");
    print("  Media storage:   ", diary::format_bytes(j_i64(root, "media_bytes")));
    print("  SQLite DB size:  ", diary::format_bytes(j_i64(root, "db_bytes")));
}

// ---- Command handlers ----

fn cmd_add(cmd_args: u8[:][:], data_dir: const u8[:], as_json: bool) {
    var title: u8[>..] = [];
    var body: u8[>..] = [];
    var mood: u8[>..] = [];
    var tags: u8[>..] = [];
    var attaches: u8[:][>..] = [];
    var has_body = false;
    var use_editor = false;

    var i = 0;
    while i < cmd_args.len {
        let a = cmd_args[i];
        if (a == "-t" || a == "--title") && i + 1 < cmd_args.len {
            title.clear();
            title.append(cmd_args[i + 1]);
            i += 2;
        } else if (a == "-m" || a == "--message") && i + 1 < cmd_args.len {
            body.clear();
            body.append(cmd_args[i + 1]);
            has_body = true;
            i += 2;
        } else if a == "--mood" && i + 1 < cmd_args.len {
            mood.clear();
            mood.append(cmd_args[i + 1]);
            i += 2;
        } else if a == "--tag" && i + 1 < cmd_args.len {
            if tags.len > 0 { tags.push(','); }
            tags.append(cmd_args[i + 1]);
            i += 2;
        } else if a == "--attach" && i + 1 < cmd_args.len {
            attaches.push(cmd_args[i + 1]);
            i += 2;
        } else if a == "--editor" {
            use_editor = true;
            i += 1;
        } else {
            // Treat bare positional args as title if unset, else body
            if title.len == 0 {
                title.append(a);
            } else {
                if body.len > 0 { body.push(' '); }
                body.append(a);
                has_body = true;
            }
            i += 1;
        }
    }

    if use_editor {
        var edited: u8[>..] = [];
        if !diary::edit_text(body, edited) {
            print_err(diary::last_error());
            return;
        }
        body.clear();
        body.append(edited);
        has_body = true;
    } else if !has_body {
        // Read interactively / from stdin until EOF
        write_stdout("Enter diary text (Ctrl-D to finish):\n");
        flush_stdout();
        read_stdin(body);
    }

    let id = diary::create_entry(title, body, mood, tags);
    if id < 0 {
        print_err(diary::last_error());
        return;
    }

    for f in attaches {
        var ajson: u8[>..] = [];
        if !diary::attach_media(id, f, data_dir, ajson) {
            print_err(diary::last_error());
        }
    }

    if as_json {
        var out: u8[>..] = [];
        if diary::get_entry_json(id, out) {
            print(out);
        }
    } else {
        print("Created entry #", id);
    }
}

fn cmd_list(cmd_args: u8[:][:], as_json: bool) {
    var tag: u8[>..] = [];
    var limit: i64 = 20;
    var include_deleted = false;

    var i = 0;
    while i < cmd_args.len {
        let a = cmd_args[i];
        if a == "--tag" && i + 1 < cmd_args.len {
            tag.clear();
            tag.append(cmd_args[i + 1]);
            i += 2;
        } else if a == "--limit" && i + 1 < cmd_args.len {
            let n, ok = parse_int(cmd_args[i + 1]);
            if ok && n > 0 { limit = n; }
            i += 2;
        } else if a == "--all" {
            include_deleted = true;
            i += 1;
        } else {
            i += 1;
        }
    }

    var out: u8[>..] = [];
    if !diary::list_entries_json(tag, limit, include_deleted, out) {
        print_err(diary::last_error());
        return;
    }
    print_entry_list(out, as_json);
}

fn cmd_view(cmd_args: u8[:][:], as_json: bool) {
    if cmd_args.len < 1 {
        print_err("usage: goosediary view <id>");
        return;
    }
    let id, ok = parse_int(cmd_args[0]);
    if !ok {
        print_err("invalid entry id");
        return;
    }
    var out: u8[>..] = [];
    if !diary::get_entry_json(id, out) {
        print_err(diary::last_error());
        return;
    }
    print_entry_detail(out, as_json);
}

fn cmd_search(cmd_args: u8[:][:], as_json: bool) {
    var query: u8[>..] = [];
    var limit: i64 = 20;

    var i = 0;
    while i < cmd_args.len {
        let a = cmd_args[i];
        if a == "--limit" && i + 1 < cmd_args.len {
            let n, ok = parse_int(cmd_args[i + 1]);
            if ok && n > 0 { limit = n; }
            i += 2;
        } else {
            if query.len > 0 { query.push(' '); }
            query.append(a);
            i += 1;
        }
    }
    if query.len == 0 {
        print_err("usage: goosediary search <query>");
        return;
    }
    var out: u8[>..] = [];
    if !diary::search_entries_json(query, limit, out) {
        print_err(diary::last_error());
        return;
    }
    print_entry_list(out, as_json);
}

fn cmd_edit(cmd_args: u8[:][:], as_json: bool) {
    if cmd_args.len < 1 {
        print_err("usage: goosediary edit <id> [-t title] [-m body] [--mood mood] [--tag tags] [--editor]");
        return;
    }
    let id, ok = parse_int(cmd_args[0]);
    if !ok {
        print_err("invalid entry id");
        return;
    }

    var cur_json: u8[>..] = [];
    if !diary::get_entry_json(id, cur_json) {
        print_err(diary::last_error());
        return;
    }
    var doc: json::Node[>..] = [];
    var decoded: u8[>..] = [];
    let root, perr = json::parse(cur_json, doc, decoded);
    guard root else {
        print_err(perr);
        return;
    }

    var title: u8[>..] = [];
    title.append(j_str(root, "title"));
    var body: u8[>..] = [];
    body.append(j_str(root, "body"));
    var mood: u8[>..] = [];
    mood.append(j_str(root, "mood"));
    var tags: u8[>..] = [];
    var update_tags = false;
    var use_editor = false;

    var i = 1;
    while i < cmd_args.len {
        let a = cmd_args[i];
        if (a == "-t" || a == "--title") && i + 1 < cmd_args.len {
            title.clear();
            title.append(cmd_args[i + 1]);
            i += 2;
        } else if (a == "-m" || a == "--message") && i + 1 < cmd_args.len {
            body.clear();
            body.append(cmd_args[i + 1]);
            i += 2;
        } else if a == "--mood" && i + 1 < cmd_args.len {
            mood.clear();
            mood.append(cmd_args[i + 1]);
            i += 2;
        } else if a == "--tag" && i + 1 < cmd_args.len {
            if tags.len > 0 { tags.push(','); }
            tags.append(cmd_args[i + 1]);
            update_tags = true;
            i += 2;
        } else if a == "--editor" {
            use_editor = true;
            i += 1;
        } else {
            i += 1;
        }
    }

    if use_editor {
        var edited: u8[>..] = [];
        if !diary::edit_text(body, edited) {
            print_err(diary::last_error());
            return;
        }
        body.clear();
        body.append(edited);
    }

    if !diary::update_entry(id, title, body, mood, tags, update_tags) {
        print_err(diary::last_error());
        return;
    }

    if as_json {
        var out: u8[>..] = [];
        if diary::get_entry_json(id, out) { print(out); }
    } else {
        print("Updated entry #", id);
    }
}

fn cmd_delete(cmd_args: u8[:][:]) {
    if cmd_args.len < 1 {
        print_err("usage: goosediary delete <id> [--hard]");
        return;
    }
    let id, ok = parse_int(cmd_args[0]);
    if !ok {
        print_err("invalid entry id");
        return;
    }
    var hard = false;
    for i in 1..cmd_args.len {
        if cmd_args[i] == "--hard" { hard = true; }
    }
    if !diary::delete_entry(id, hard) {
        print_err(diary::last_error());
        return;
    }
    if hard {
        print("Permanently deleted entry #", id);
    } else {
        print("Deleted entry #", id, " (soft-delete tombstone recorded for sync)");
    }
}

fn cmd_trash(cmd_args: u8[:][:], as_json: bool) {
    var limit: i64 = 50;
    var i = 0;
    while i < cmd_args.len {
        if cmd_args[i] == "--limit" && i + 1 < cmd_args.len {
            let n, ok = parse_int(cmd_args[i + 1]);
            if ok && n > 0 { limit = n; }
            i += 2;
        } else {
            i += 1;
        }
    }
    var out: u8[>..] = [];
    if !diary::list_trash_json(limit, out) {
        print_err(diary::last_error());
        return;
    }
    print_entry_list(out, as_json);
}

fn cmd_restore(cmd_args: u8[:][:]) {
    if cmd_args.len < 1 {
        print_err("usage: goosediary restore <id>");
        return;
    }
    let id, ok = parse_int(cmd_args[0]);
    if !ok {
        print_err("invalid entry id");
        return;
    }
    if !diary::restore_entry(id) {
        print_err(diary::last_error());
        return;
    }
    print("Restored entry #", id);
}

fn cmd_attach(cmd_args: u8[:][:], data_dir: const u8[:], as_json: bool) {
    if cmd_args.len < 2 {
        print_err("usage: goosediary attach <entry_id> <file> [file2 ...]");
        return;
    }
    let id, ok = parse_int(cmd_args[0]);
    if !ok {
        print_err("invalid entry id");
        return;
    }
    for i in 1..cmd_args.len {
        var out: u8[>..] = [];
        if !diary::attach_media(id, cmd_args[i], data_dir, out) {
            print_err(diary::last_error());
        } else if as_json {
            print(out);
        } else {
            var doc: json::Node[>..] = [];
            var decoded: u8[>..] = [];
            let root, _ = json::parse(out, doc, decoded);
            if root {
                print("Attached [", j_i64(root, "id"), "] (", j_str(root, "kind"), ") ",
                      j_str(root, "original_name"), " (", diary::format_bytes(j_i64(root, "size_bytes")),
                      ") -> ", j_str(root, "storage_rel"));
            }
        }
    }
}

fn cmd_media(cmd_args: u8[:][:], as_json: bool) {
    var entry_id: i64 = 0;
    if cmd_args.len >= 1 {
        let id, ok = parse_int(cmd_args[0]);
        if !ok {
            print_err("invalid entry id");
            return;
        }
        entry_id = id;
    }
    var out: u8[>..] = [];
    if !diary::list_media_json(entry_id, out) {
        print_err(diary::last_error());
        return;
    }
    print_media_list(out, as_json);
}

fn cmd_open(cmd_args: u8[:][:], data_dir: const u8[:]) {
    if cmd_args.len < 1 {
        print_err("usage: goosediary open <attachment_id>");
        return;
    }
    let aid, ok = parse_int(cmd_args[0]);
    if !ok {
        print_err("invalid attachment id");
        return;
    }
    var path: u8[>..] = [];
    if !diary::get_media_path(aid, data_dir, path) {
        print_err(diary::last_error());
        return;
    }
    if !diary::open_file(path) {
        print_err("failed to launch OS viewer");
        return;
    }
    print("Opened: ", path);
}

fn cmd_rm_media(cmd_args: u8[:][:]) {
    if cmd_args.len < 1 {
        print_err("usage: goosediary rm-media <attachment_id> [--hard]");
        return;
    }
    let aid, ok = parse_int(cmd_args[0]);
    if !ok {
        print_err("invalid attachment id");
        return;
    }
    var hard = false;
    for i in 1..cmd_args.len {
        if cmd_args[i] == "--hard" { hard = true; }
    }
    if !diary::delete_media(aid, hard) {
        print_err(diary::last_error());
        return;
    }
    print("Removed attachment #", aid);
}

fn cmd_export(cmd_args: u8[:][:]) {
    if cmd_args.len < 1 {
        print_err("usage: goosediary export <id>");
        return;
    }
    let id, ok = parse_int(cmd_args[0]);
    if !ok {
        print_err("invalid entry id");
        return;
    }
    var out: u8[>..] = [];
    if !diary::get_entry_json(id, out) {
        print_err(diary::last_error());
        return;
    }
    print_entry_markdown(out);
}

fn cmd_stats(data_dir: const u8[:], as_json: bool) {
    var out: u8[>..] = [];
    if !diary::stats_json(data_dir, out) {
        print_err(diary::last_error());
        return;
    }
    print_stats(out, data_dir, as_json);
}

fn cmd_sync(cmd_args: u8[:][:], data_dir: const u8[:], as_json: bool) {
    if cmd_args.len >= 1 && cmd_args[0] == "config" {
        var url: u8[>..] = [];
        var token: u8[>..] = [];
        var enc_key: u8[>..] = [];
        var set_token = false;
        var set_key = false;
        var i = 1;
        while i < cmd_args.len {
            let a = cmd_args[i];
            if a == "--url" && i + 1 < cmd_args.len {
                url.clear();
                url.append(cmd_args[i + 1]);
                i += 2;
            } else if a == "--token" && i + 1 < cmd_args.len {
                token.clear();
                token.append(cmd_args[i + 1]);
                set_token = true;
                i += 2;
            } else if a == "--key" && i + 1 < cmd_args.len {
                enc_key.clear();
                enc_key.append(cmd_args[i + 1]);
                set_key = true;
                i += 2;
            } else {
                i += 1;
            }
        }
        if url.len == 0 && !set_token && !set_key {
            print_err("usage: goosediary sync config --url <http://host:8080> [--token <secret>] [--key <passphrase>]");
            return;
        }
        if (url.len > 0 || set_token) && !diary::sync_set_config(url, token, set_token) {
            print_err(diary::last_error());
            return;
        }
        if set_key && !diary::sync_set_enc_key(enc_key) {
            print_err(diary::last_error());
            return;
        }
        print("Saved sync configuration.");
        return;
    }

    if cmd_args.len >= 1 && cmd_args[0] == "status" {
        var out: u8[>..] = [];
        if !diary::sync_config_json(out) {
            print_err(diary::last_error());
            return;
        }
        if as_json {
            print(out);
            return;
        }
        var doc: json::Node[>..] = [];
        var dec: u8[>..] = [];
        let root, perr = json::parse(out, doc, dec);
        guard root else { print_err(perr); return; }
        let url = j_str(root, "remote_url");
        let last = j_i64(root, "last_sync_at");
        print("Sync Status:");
        print("  Remote URL:          ", if url.len > 0 { url } else { "(not configured)" });
        print("  Auth token:          ", if j_bool(root, "has_token") { "(configured)" } else { "(none)" });
        print("  E2E Encryption:      ", if j_bool(root, "e2ee_enabled") { "(enabled - AES-256-CTR + HMAC)" } else { "(disabled)" });
        let last_str: u8[>..] = if last > 0 { diary::format_time(last) } else { "never" };
        print("  Last sync:           ", last_str);
        print("  Pending entries:     ", j_i64(root, "pending_entries"));
        print("  Pending attachments: ", j_i64(root, "pending_attachments"));
        return;
    }

    // Default: sync [now]
    var url: u8[>..] = [];
    var token: u8[>..] = [];
    var full = false;
    var i = 0;
    if cmd_args.len >= 1 && cmd_args[0] == "now" { i = 1; }
    while i < cmd_args.len {
        let a = cmd_args[i];
        if a == "--url" && i + 1 < cmd_args.len {
            url.clear();
            url.append(cmd_args[i + 1]);
            i += 2;
        } else if a == "--token" && i + 1 < cmd_args.len {
            token.clear();
            token.append(cmd_args[i + 1]);
            i += 2;
        } else if a == "--full" {
            full = true;
            i += 1;
        } else {
            i += 1;
        }
    }

    var summary: u8[>..] = [];
    var serr: u8[>..] = [];
    if !diary::sync_now(data_dir, url, token, full, summary, serr) {
        print_err(serr);
        return;
    }
    if as_json {
        print(summary);
        return;
    }
    var doc: json::Node[>..] = [];
    var dec: u8[>..] = [];
    let root, _ = json::parse(summary, doc, dec);
    if root {
        print("Sync complete:");
        print("  Pushed:     ", j_i64(root, "pushed_entries"), " entries, ", j_i64(root, "pushed_attachments"), " attachments (", j_i64(root, "uploaded_media"), " media uploaded)");
        print("  Pulled:     ", j_i64(root, "pulled_entries"), " entries, ", j_i64(root, "pulled_attachments"), " attachments (", j_i64(root, "downloaded_media"), " media downloaded)");
        print("  Server ts:  ", diary::format_time(j_i64(root, "server_time")));
    }
}

// ---- Entry point ----

fn run() {
    let argv = args();
    var data_dir = diary::default_data_dir();
    var as_json = false;
    var rest: u8[:][>..] = [];

    var i = 1;
    while i < argv.len {
        let a = argv[i];
        if a == "--dir" && i + 1 < argv.len {
            data_dir.clear();
            data_dir.append(argv[i + 1]);
            i += 2;
        } else if a == "--json" {
            as_json = true;
            i += 1;
        } else {
            rest.push(a);
            i += 1;
        }
    }

    if rest.len == 0 || rest[0] == "help" || rest[0] == "-h" || rest[0] == "--help" {
        print_help();
        return;
    }

    let cmd = rest[0];
    let cmd_args = rest[1..];

    if !diary::open(data_dir) {
        die(diary::last_error());
    }

    if cmd == "add" || cmd == "new" {
        cmd_add(cmd_args, data_dir, as_json);
    } else if cmd == "list" || cmd == "ls" {
        cmd_list(cmd_args, as_json);
    } else if cmd == "view" || cmd == "show" {
        cmd_view(cmd_args, as_json);
    } else if cmd == "search" || cmd == "find" {
        cmd_search(cmd_args, as_json);
    } else if cmd == "edit" {
        cmd_edit(cmd_args, as_json);
    } else if cmd == "delete" || cmd == "rm" {
        cmd_delete(cmd_args);
    } else if cmd == "trash" {
        cmd_trash(cmd_args, as_json);
    } else if cmd == "restore" {
        cmd_restore(cmd_args);
    } else if cmd == "attach" {
        cmd_attach(cmd_args, data_dir, as_json);
    } else if cmd == "media" {
        cmd_media(cmd_args, as_json);
    } else if cmd == "open" {
        cmd_open(cmd_args, data_dir);
    } else if cmd == "rm-media" {
        cmd_rm_media(cmd_args);
    } else if cmd == "export" {
        cmd_export(cmd_args);
    } else if cmd == "stats" {
        cmd_stats(data_dir, as_json);
    } else if cmd == "sync" {
        cmd_sync(cmd_args, data_dir, as_json);
    } else {
        print_err(str("unknown command: ", cmd));
        print_help();
    }

    diary::close();
}
