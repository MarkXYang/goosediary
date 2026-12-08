# goosediary — Test Plan & Verification Document

## 1. Scope
This document defines the test plan, automated test suite, manual verification procedures, and recorded test results for **goosediary Phase 1** (Goose shared core + embedded SQLite3 with FTS5 + content-addressed picture/video attachments + Desktop CLI).

## 2. Test Environment
- **OS:** Linux (x86_64)
- **Compiler:** Goose `v2026.4-64-ga5ab89f3-dirty` (`/home/mark/code/goose/build/goose`) + GCC (`cc -O2`)
- **Database Engine:** Embedded SQLite3 amalgamation (`3.47.2`) compiled with `-DSQLITE_ENABLE_FTS5 -DSQLITE_THREADSAFE=1`
- **Binary Under Test:** `build/goosediary` (~1.6 MB self-contained executable)

## 3. Running Automated Tests

```bash
cd /home/mark/projects/goosediary
make test
```

The test harness (`tests/run_tests.sh`) runs against an isolated temporary directory (`mktemp -d`) so it never touches your real `~/.goosediary` data.

---

## 4. Test Matrix (Phase 1)

| ID | Category | Test Case | Expected Result | Status |
| :--- | :--- | :--- | :--- | :--- |
| **TC-01** | CLI / Help | Run `goosediary help` | Prints CLI usage and command summary | PASS |
| **TC-02** | Entry CRUD | `add` with `-t`, `-m`, `--mood`, repeated `--tag`, and image + video `--attach` | Creates entry `#1` with UUIDv4, timestamps, tags, and 2 attachments | PASS |
| **TC-03** | Entry CRUD | `add` with body piped via `stdin` and comma-separated `--tag` | Creates entry `#2` with piped body and parsed tags | PASS |
| **TC-04** | Query / List | `list` | Displays entries in reverse chronological order with tags, mood, and `[media: N]` badge | PASS |
| **TC-05** | Query / Filter | `list --tag TRAVEL` (mixed case) | Case-insensitive match returns only matching entries | PASS |
| **TC-06** | Query / Detail | `view 1` | Displays title, UUID, timestamps, mood, tags, body, and image/video attachment details | PASS |
| **TC-07** | Full-Text Search | `search "summit"` and `search "goose"` | SQLite FTS5 matches terms across title, body, and tags | PASS |
| **TC-08** | Update & FTS5 Sync | `edit 2` with new title, body, and tags | Updates row, bumps `updated_at`, re-indexes FTS5 (new terms found, removed terms no longer match) | PASS |
| **TC-09** | Media & Dedup | `attach 2` with duplicate `photo.png` + generic `notes.txt` | Detects MIME/kind (`image`, `video`, `file`); SHA-256 deduplicates identical blobs (3 files on disk for 4 attachment records) | PASS |
| **TC-10** | Media Listing | `media 1` | Lists only attachments belonging to entry `#1` | PASS |
| **TC-11** | Export | `export 1` | Outputs valid Markdown with H1 title, metadata, body, `![...]` for images, and links for videos | PASS |
| **TC-12** | JSON & Stats | `--json stats` | Outputs valid JSON with accurate `entries`, `deleted_entries`, `tags`, `attachments`, `images`, `videos`, `media_bytes`, `db_bytes` | PASS |
| **TC-13** | Media Removal | `rm-media 4` | Soft-deletes attachment `#4`; hidden from subsequent `media` listing | PASS |
| **TC-14** | Soft Delete (Sync) | `delete 1` | Sets `deleted_at` tombstone; hidden from `list` and `search`, visible in `list --all` with `[DELETED]` | PASS |
| **TC-15** | Hard Delete | `delete 1 --hard` | Permanently removes entry `#1` (and cascades `entry_tags`/`attachments`); absent from `list --all` | PASS |
| **TC-16** | Error Handling | `view 999` and `attach 2 missing.jpg` | Reports clean error messages on `stderr` without crashing or corrupting DB | PASS |

---

## 5. Manual Verification Checklist
Interactive OS-dependent features that require a desktop session:

1. **`$EDITOR` Composition & Editing:**
   - Run `EDITOR=nano ./build/goosediary add -t "Editor Test" --editor`
   - Type multi-line text, save & exit → verify text is stored via `view`.
   - Run `EDITOR=nano ./build/goosediary edit <id> --editor` → verify existing body loads in editor and updates on save.
2. **OS Media Viewer (`open`):**
   - Attach a real `.jpg`/`.png` and `.mp4` file.
   - Run `./build/goosediary open <attachment_id>` → verify the OS image viewer / video player launches without blocking the terminal.
3. **Interactive Stdin Entry:**
   - Run `./build/goosediary add -t "Interactive"` (without `-m`), type multiple lines, press `Ctrl-D` → verify entry is saved cleanly.
4. **Database Durability & Schema Inspection:**
   - Inspect `~/.goosediary/diary.db` with `sqlite3` CLI (`PRAGMA integrity_check;`) → returns `ok`.
5. **LAN / Private Cloud Sync (Live Server Test):**
   - Start the sync server on your host/LAN IP (default port `8080`):
     ```bash
     # Option A: Local dev mode (SQLite, no Docker)
     GOOSEDIARY_TOKEN=<password> python3 server/sync_server.py

     # Option B: Private cloud mode (Docker + PostgreSQL)
     cd server && GOOSEDIARY_TOKEN=<password> docker compose up -d --build
     ```
   - Verify the server is reachable:
     ```bash
     curl http://<host-ip>:8080/health
     ```
     Expected: `{"status": "ok", ...}`
   - Configure the CLI (always include scheme `http://` and port `:8080`) and verify status:
     ```bash
     goosediary sync config --url http://<host-ip>:8080 --token <password>
     goosediary sync status
     ```
     Expected: Shows `Remote URL: http://<host-ip>:8080`, `Auth token: (configured)`, and pending entry/attachment counts.
   - Run full sync:
     ```bash
     goosediary sync --full
     ```
     Expected: `Sync complete:` with pushed/pulled entry and media counts and updated `Last sync` timestamp.
   - Negative check (unreachable server / omitted port):
     - Configuring `--url <host-ip>` without `:8080` (or stopping the server) and running `goosediary sync --full` cleanly reports `error: sync push failed (HTTP 0):` without corrupting local data.
6. **Desktop GUI (`build/goosediary-gui`, Phase 3):**
   - Build and launch: `make gui && ./build/goosediary-gui`
   - Click **+ New**, enter title, mood, tags, and multi-line body, click **Save** → verify entry appears in left timeline and persists after restart.
   - Type in the top-left **Search diary (FTS5)…** box → verify timeline filters live.
   - Click **Attach…**, pick a `.png`/`.jpg` and a `.mp4` → verify image renders an inline thumbnail and video shows a card with **Play** (opens OS player) and **×** (removes attachment).
   - Click the gear icon (**Sync Settings**), enter `http://<host-ip>:8080` and token, click **Save Settings**, then click **Sync** → verify status bar reports pushed/pulled counts and timeline refreshes.

---

## 6. Verification Record

- **Date:** 2026-12-06
- **Command:** `make test`
- **Phase 1 & 6 Result (`tests/run_tests.sh`):** **43 / 43 assertions passed, 0 failed** (including `TC-17` Trash & Restore with FTS5 re-indexing)
- **Phase 2 & 6 Result (`tests/test_sync.sh`):** **18 / 18 assertions passed, 0 failed** (including `SC-08` Restore propagation across synced devices)
  - `SC-01`: Sync server `/health` check
  - `SC-02`: Device A pushes entry + 2 attachments + uploads image & video blobs
  - `SC-03`: Invalid Bearer token rejected with HTTP `401`
  - `SC-04`: Device B pulls entry + downloads both media blobs (verified byte-for-byte with `cmp`) + FTS5 search hit
  - `SC-05`: Bidirectional edit & new entry from Device B synced back to Device A with FTS5 re-indexing
  - `SC-06`: Soft-delete tombstone propagated from Device A to Device B (`list` hides it, `list --all` shows `[DELETED]`)
  - `SC-07`: `sync status` accurately reports configured URL and auth state
- **Phase 5 Result (`tests/test_e2ee.sh`):** **12 / 12 assertions passed, 0 failed**
  - `E2E-01`: Device A enables E2EE (`--key`), pushes encrypted entry & encrypted image blob
  - `E2E-02`: Zero-knowledge server proof — server DB stores `GDE1:` ciphertext (no plaintext title/body) and server media blob starts with `GDE1` (no plaintext PNG bytes)
  - `E2E-03`: Device B with wrong passphrase cleanly fails HMAC verification
  - `E2E-04`: Device B with correct passphrase decrypts entry, re-indexes FTS5, and recovers photo byte-for-byte
- **Total:** **73 / 73 passed, 0 failed**
- **Build Artifacts Verified:** `build/goosediary` (1.6 MB, linked cleanly with embedded SQLite3 FTS5 + Goose runtime)

---

## 7. Planned Test Coverage for Future Phases
- **Phase 2 (Cloud & Private Cloud Sync):**
  - Incremental push/pull against PostgreSQL sync server (Dockerized)
  - Conflict resolution on concurrent edits (`updated_at` / last-write-wins or conflict copy)
  - Tombstone propagation for soft-deleted entries & attachments
  - S3-compatible upload/download verification against MinIO (private cloud) and Google Cloud Storage
- **Phase 3 (Desktop GUI):**
  - Timeline rendering, search filtering, image thumbnail rendering, video playback launch
7. **Android App (`android/`, Phases 4–7):**
   - Build debug APK: `cd android && ./gradlew assembleDebug` → produces `app/build/outputs/apk/debug/app-debug.apk`.
   - Install on device/emulator: `adb install -r android/app/build/outputs/apk/debug/app-debug.apk`.
   - Create an entry, attach media via **Gallery**, **Photo** (camera), and **Video** (camera), verify inline thumbnail, fullscreen photo viewer, and in-app video playback.
   - Test **Trash & Restore**: delete an entry (confirm dialog), open the **Trash** icon in top bar, tap **Restore**, and verify it returns to the timeline.
   - Open **Settings** (gear icon): test **Appearance** (System/Light/Dark), **E2EE Passphrase**, **Background auto-sync** (Wi-Fi only + 15m/1h/6h interval), and **App Lock** (PIN + Biometric).
8. **Private Cloud HTTPS (`server/`, Phase 8):**
   - Copy `server/.env.example` → `server/.env`, set `DOMAIN`, `POSTGRES_PASSWORD`, `GOOSEDIARY_TOKEN`.
   - Start with `cd server && docker compose --profile https up -d --build`.
   - Verify `curl https://<DOMAIN>/health` returns `{"status": "ok", "db": "postgresql", ...}` with valid TLS cert and `Strict-Transport-Security` header.
