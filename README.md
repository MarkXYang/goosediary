# goosediary

A cross-platform personal diary written in **Goose** with an offline-first **SQLite3 (FTS5)** database and content-addressed **picture & video** attachment storage, architected for future **PostgreSQL private cloud sync**, **Desktop GUI**, and **Android**.

## Architecture

```
goosediary/
├── main.goose                  # CLI entry point
├── core/
│   ├── diary.goose             # Shared Goose core library (CLI, future GUI & Android JNI)
│   └── c_shims/
│       ├── diary_shim.h        # Thin Goose FFI bridge
│       └── diary_shim.c        # Pure C SQLite3 + FTS5 + SHA-256 + UUIDv4 + OS helpers
├── cli/
│   └── app.goose               # Phase 1 Desktop CLI
├── third_party/
│   └── sqlite/                 # Embedded SQLite3 amalgamation (FTS5 enabled)
└── Makefile
```

### Roadmap
- **Phase 1 (Done):** Shared Goose core + embedded SQLite3 (WAL + FTS5) + content-addressed picture/video attachments + Desktop CLI.
- **Phase 2 (Done):** Cloud & Private Cloud Sync — PostgreSQL-backed self-hosted sync server ([server/](server/README.md)) + S3-compatible media storage (Google Cloud Storage / MinIO / local disk) + bidirectional `goosediary sync` CLI.
- **Phase 3 (Done):** Desktop GUI (`make gui` → `build/goosediary-gui`) built with **Goose + GTK4**, featuring live FTS5 search, multi-line editor, inline image thumbnails, video playback launch, and one-click cloud sync.
- **Phase 4 (Done):** Android app ([android/](android/README.md)) built with **Kotlin + Jetpack Compose + SQLite3**, featuring Dark Mode, adaptive app icon, Photo/Video Picker, inline thumbnails, fullscreen photo & in-app video viewer, and bidirectional sync.
- **Phase 5 (Done):** **End-to-End Encryption (GDE1)** (`PBKDF2-HMAC-SHA256` + `AES-256-CTR` + `HMAC-SHA256`, written in Zen-C `diary_crypto.zc` for Desktop and Kotlin `E2eeCrypto.kt` for Android) encrypting diary entries & media blobs before upload — plus **Android PIN & Biometric App Lock**.
- **Phase 6 (Done) — Trash & Restore:** `goosediary trash` & `goosediary restore <id>` CLI commands + Trash bin view with Restore / Delete Forever in both GTK4 Desktop GUI and Android (syncs restores across devices).
- **Phase 7 (Done) — Android Camera & Auto-Sync:** In-app camera photo & video capture (`FileProvider` + `TakePicture` / `CaptureVideo`) + periodic background auto-sync (`WorkManager`) with Wi-Fi-only and interval (15m / 1h / 6h) controls.
- **Phase 8 (Done) — Private Cloud HTTPS:** Automatic TLS reverse proxy ([server/Caddyfile](server/Caddyfile) + `https` profile in [server/docker-compose.yml](server/docker-compose.yml) + [server/.env.example](server/.env.example)) for secure remote sync over cellular/public Wi-Fi.
- **Phase 9 (Planned) — Calendar & Mood View:** Monthly calendar picker, writing streaks, and mood timeline in both GTK4 Desktop GUI and Android.
- **Phase 10 (Planned) — Desktop Packaging & Full Backup:** `make install` with Linux `.desktop` launcher (`goosediary.svg`), GTK4 dark mode toggle, and full-diary Markdown/ZIP backup export.

## Documentation
- **[Usage Guide](docs/USAGE.md)** — Full command reference, media handling, `--json` scripting, and backup instructions.
- **[Test Plan & Verification](docs/TESTING.md)** — Automated test suite (`make test`), test matrix, and verification results.

## Build

```bash
make
```

Override the Goose compiler path if needed:
```bash
make GOOSE=/path/to/goose
```

## Usage

By default, data is stored in `~/.goosediary/` (`diary.db` + `media/`). Override with `GOOSEDIARY_DIR` or `--dir <path>`.

```bash
# Create an entry with tags, mood, and a picture/video attachment
./build/goosediary add -t "Weekend Hike" -m "Great views from the ridge!" \
  --mood happy --tag outdoors --tag travel --attach photo.jpg --attach clip.mp4

# List recent entries (or filter by tag)
./build/goosediary list
./build/goosediary list --tag travel

# View a full entry with attachments
./build/goosediary view 1

# Full-text search (SQLite FTS5)
./build/goosediary search "ridge"

# Attach more pictures or videos to an entry
./build/goosediary attach 1 sunset.png

# List attachments and open one in the OS viewer
./build/goosediary media 1
./build/goosediary open 1

# Edit an entry (inline or in $EDITOR)
./build/goosediary edit 1 -t "Weekend Hike (Updated)" --tag "outdoors,hiking"
./build/goosediary edit 1 --editor

# Export an entry to Markdown
./build/goosediary export 1

# Soft-delete (sync tombstone) or permanently delete
./build/goosediary delete 1
./build/goosediary delete 1 --hard

# Database and media stats
./build/goosediary stats

# Machine-readable JSON output for scripts / GUI
./build/goosediary --json list
```
