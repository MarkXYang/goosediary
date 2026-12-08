# goosediary Android App (Phase 4)

Offline-first Android client for **goosediary** built with **Kotlin + Jetpack Compose + SQLite3**, 100% compatible with the Phase 2 PostgreSQL private cloud sync server and Desktop CLI / GTK4 GUI.

## Features
- **Offline-first SQLite database** with the exact same schema (`entries`, `tags`, `entry_tags`, `attachments`, `sync_state`).
- **Live search** across titles, bodies, moods, and tags.
- **Pictures & Videos:** Attach photos and videos via Android Photo Picker (**Gallery**) OR capture directly in-app with the **Photo** / **Video** camera buttons (`FileProvider`), stored in content-addressed `media/<sha256>.<ext>` with SHA-256 deduplication.
- **Inline photo thumbnails**, fullscreen image viewer, and **in-app video player** (`VideoView` + `MediaController`).
- **Bidirectional Cloud / Private Cloud Sync** (`SyncClient.kt`) with E2EE (`GDE1`), Bearer token auth, last-write-wins, Trash & Restore, and optional **Background Auto-Sync** (`WorkManager` with Wi-Fi-only & 15m/1h/6h interval controls).
- **Dark Mode & App Lock:** System/Light/Dark theme selector, adaptive launcher icon, and 4–6 digit PIN + Biometric unlock.

## Build & Install

```bash
cd android
./gradlew assembleDebug
```

The debug APK is generated at:
`android/app/build/outputs/apk/debug/app-debug.apk`

Install to a connected Android device or emulator:
```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

## Syncing with Your Private Cloud Server
1. Open **GooseDiary** on Android and tap the **Settings (gear)** icon.
2. Enter your sync server URL (e.g. `http://10.0.0.170:8080`) and your auth token.
3. Tap **Save & Full Sync** (or tap the **Sync** refresh icon anytime).
