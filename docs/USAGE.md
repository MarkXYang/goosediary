# goosediary — Usage Guide

`goosediary` is a fast, offline-first personal diary CLI built with **Goose** and an embedded **SQLite3 (FTS5)** database, with first-class support for **picture and video attachments**.

---

## 1. Building & Installing

### Prerequisites
- Goose compiler (default path in `Makefile`: `/home/mark/code/goose/build/goose`)
- A C compiler (`cc` / `gcc` / `clang`)

### Build
```bash
cd /home/mark/projects/goosediary
make        # Builds CLI: build/goosediary
make gui    # Builds Desktop GUI (requires libgtk-4-dev): build/goosediary-gui
```

To launch the Desktop GUI:
```bash
./build/goosediary-gui
./build/goosediary-gui --dir /path/to/my-diary
```
The GUI shares the exact same `~/.goosediary/diary.db` and `media/` folder as the CLI, and includes live FTS5 search, a multi-line editor, inline picture thumbnails, video playback launch, **Attach…** file picker, **Sync**, and **Sync Settings** (gear icon).

If your Goose binary is in another location:
```bash
make GOOSE=/path/to/goose
```

This produces a single self-contained binary at `build/goosediary` (~1.6 MB).

### Optional: Add to PATH
```bash
ln -sf /home/mark/projects/goosediary/build/goosediary ~/.local/bin/goosediary
```

---

## 2. Data Directory & Storage Layout

By default, `goosediary` stores all data in `~/.goosediary/`:

```text
~/.goosediary/
├── diary.db        # SQLite3 database (entries, tags, FTS5 index, attachment metadata)
└── media/          # Content-addressed pictures, videos, and files (<sha256>.<ext>)
```

You can override the storage directory in two ways:
1. **Per-command flag:** `goosediary --dir /path/to/my-diary list`
2. **Environment variable:** `export GOOSEDIARY_DIR=/path/to/my-diary`

---

## 3. Global Options

Global options can be placed before the subcommand:

| Option | Description |
| :--- | :--- |
| `--dir <path>` | Override the data directory (default: `$GOOSEDIARY_DIR` or `~/.goosediary`) |
| `--json` | Output raw JSON instead of human-readable text (great for scripts and GUI frontends) |

---

## 4. Command Reference

### `add` (alias: `new`) — Create a Diary Entry
```bash
goosediary add [options]
```
| Option | Description |
| :--- | :--- |
| `-t`, `--title <text>` | Entry title |
| `-m`, `--message <text>` | Entry body text |
| `--mood <text>` | Optional mood label (e.g., `happy`, `calm`, `focused`, `tired`) |
| `--tag <tag>` | Add tag(s); repeatable or comma-separated (e.g., `--tag work,ideas`) |
| `--attach <file>` | Attach a picture, video, or file; repeatable |
| `--editor` | Open `$VISUAL` / `$EDITOR` (fallback: `vi`) to write the body |

**Examples:**
```bash
# Quick inline entry
goosediary add -t "Morning Run" -m "Ran 5km around the park." --mood energized --tag fitness

# Entry with photos and a video
goosediary add -t "Beach Trip" -m "Golden hour at the coast." \
  --tag travel --tag family \
  --attach ~/Pictures/sunset.jpg \
  --attach ~/Videos/waves.mp4

# Write a long entry in your editor
goosediary add -t "Weekly Reflection" --tag journal --editor

# Pipe text from stdin
cat notes.txt | goosediary add -t "Imported Notes" --tag archive

# Interactive stdin (press Ctrl-D when finished)
goosediary add -t "Evening Thoughts"
```

---

### `list` (alias: `ls`) — List Entries
```bash
goosediary list [--tag <tag>] [--limit <n>] [--all]
```
- `--tag <tag>` — Filter by tag (case-insensitive)
- `--limit <n>` — Maximum entries to show (default: `20`)
- `--all` — Include soft-deleted entries (marked `[DELETED]`)

**Examples:**
```bash
goosediary list
goosediary list --tag travel --limit 50
goosediary list --all
```

---

### `view` (alias: `show`) — View a Full Entry
```bash
goosediary view <id>
```
Displays the entry's title, UUID, creation/update timestamps, mood, tags, full body, and any attached pictures/videos with their attachment IDs and sizes.

---

### `search` (alias: `find`) — Full-Text Search
```bash
goosediary search <query> [--limit <n>]
```
Powered by **SQLite FTS5** (`unicode61` tokenizer), searching across **titles, bodies, and tags** ranked by relevance (`bm25`).

**Examples:**
```bash
goosediary search "coast"
goosediary search "sunset OR waves"
goosediary search "travel" --limit 10
```

---

### `edit` — Edit an Existing Entry
```bash
goosediary edit <id> [-t <title>] [-m <body>] [--mood <mood>] [--tag <tags>] [--editor]
```
Only the fields you pass are modified; others are preserved. Passing `--tag` replaces the entry's tag set. FTS5 search indexes are automatically updated.

**Examples:**
```bash
goosediary edit 1 -t "Morning Run (5km PB)" --mood proud
goosediary edit 1 --editor
goosediary edit 1 --tag "fitness,running,pb"
```

---

### `delete` (alias: `rm`), `trash`, and `restore` — Soft-Delete & Trash Recovery
```bash
goosediary delete <id> [--hard]
goosediary trash [--limit <n>]
goosediary restore <id>
```
- **Default (`delete <id>`):** Moves the entry to Trash (sets a `deleted_at` tombstone) and removes it from `list` and `search`. Soft-deletes propagate across synced devices.
- **`trash`:** Lists all soft-deleted entries in the Trash bin.
- **`restore <id>`:** Recovers a soft-deleted entry from Trash, re-indexes FTS5, and bumps `updated_at` so other synced devices restore it too.
- **`delete <id> --hard`:** Permanently deletes the entry and its tag/attachment records from SQLite.

---

### `attach` — Attach Pictures, Videos, or Files
```bash
goosediary attach <entry_id> <file> [file2 ...]
```
Copies each file into `<data_dir>/media/<sha256>.<ext>` and records its metadata in SQLite.

- **Supported image extensions** (`kind = image`): `.jpg`, `.jpeg`, `.png`, `.gif`, `.webp`, `.bmp`, `.heic`, `.avif`, `.svg`
- **Supported video extensions** (`kind = video`): `.mp4`, `.m4v`, `.mov`, `.mkv`, `.webm`, `.avi`
- **Other extensions:** Stored as `kind = file` (`application/octet-stream`)
- **Automatic deduplication:** Attaching the same file to multiple entries stores only one physical copy on disk.

---

### `media` — List Attachments
```bash
goosediary media [entry_id]
```
- With `entry_id`: Lists attachments for that specific entry.
- Without `entry_id`: Lists the 100 most recent attachments across the diary.

---

### `open` — Open a Picture or Video
```bash
goosediary open <attachment_id>
```
Launches the attached picture or video in your system's default viewer (`xdg-open` on Linux, `open` on macOS) without blocking the terminal.

---

### `rm-media` — Remove an Attachment
```bash
goosediary rm-media <attachment_id> [--hard]
```
Soft-deletes (default) or permanently deletes (`--hard`) an attachment record.

---

### `export` — Export Entry to Markdown
```bash
goosediary export <id>
```
Prints the entry as clean Markdown (with `![name](media/...)` for images and links for videos) to `stdout`:
```bash
goosediary export 1 > entry_1.md
```

---

### `stats` — Show Diary Statistics
```bash
goosediary stats
```
Displays total entries, deleted tombstones, tag count, attachment counts (images vs. videos), total media size, and SQLite DB file size.

---

### `sync` — Cloud, Private Cloud & E2E Encrypted Sync (Phases 2 & 5)
```bash
# Save remote sync server URL, bearer token, and optional E2EE passphrase
goosediary sync config --url http://your-server:8080 --token "your-secret-token" --key "your-e2ee-passphrase"

# Check sync & encryption status
goosediary sync status

# Run bidirectional sync (encrypts & uploads missing photos/videos, pushes encrypted metadata, pulls & decrypts)
goosediary sync
goosediary sync --full   # Force full resync from epoch 0
```
Environment variable overrides: `GOOSEDIARY_SYNC_URL`, `GOOSEDIARY_SYNC_TOKEN`, and `GOOSEDIARY_SYNC_KEY`. When an E2EE passphrase is set, entries and media blobs are encrypted locally with `PBKDF2-HMAC-SHA256` + `AES-256-CTR` + `HMAC-SHA256` (`GDE1` format) before leaving the device, so the sync server and cloud bucket never see plaintext data. See [server/README.md](../server/README.md) to deploy your own PostgreSQL private cloud or connect Google Cloud Storage.

---

## 5. Scripting with `--json`

Combine `--json` with tools like `jq` for custom workflows:
```bash
# Get all entries as JSON
goosediary --json list --limit 100 | jq '.[] | {id, title, tags}'

# Get total media bytes
goosediary --json stats | jq '.media_bytes'
```

---

## 6. Backup & Recovery

Because `goosediary` is self-contained inside `~/.goosediary/`:
```bash
# Create a timestamped backup archive
tar -czf "goosediary-backup-$(date +%Y%m%d).tar.gz" -C ~ .goosediary
```
To restore, extract the archive back to `~/` (or any folder and point `GOOSEDIARY_DIR` to it).

---

## 7. Troubleshooting

- **`error: cannot open file: ...`** — Verify the attachment path exists and is readable.
- **Editor doesn't open on `--editor`** — Set `export EDITOR=nano` (or `vim`, `code --wait`).
- **`open` doesn't launch a viewer** — Ensure `xdg-open` (Linux desktop) or `open` (macOS) is installed and a GUI session (`DISPLAY` / `WAYLAND_DISPLAY`) is active.
