#!/usr/bin/env bash
# Phase 2 Two-Device Cloud Sync integration test for goosediary
set -u

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${ROOT_DIR}/build/goosediary"
SERVER="${ROOT_DIR}/server/sync_server.py"

if [ ! -x "$BIN" ]; then
    echo "FAIL: binary not found at $BIN"
    exit 1
fi

TMPDIR="$(mktemp -d /tmp/goosediary_sync_test.XXXXXX)"
SERVER_PID=""
cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill "$SERVER_PID" 2>/dev/null || true
        wait "$SERVER_PID" 2>/dev/null || true
    fi
    rm -rf "$TMPDIR"
}
trap cleanup EXIT

PORT=18943
TOKEN="test-sync-secret-42"
URL="http://127.0.0.1:${PORT}"

HOST=127.0.0.1 PORT=$PORT \
  DATABASE_URL="sqlite:///$TMPDIR/server/sync.db" \
  MEDIA_BACKEND=local \
  MEDIA_DIR="$TMPDIR/server/media" \
  GOOSEDIARY_TOKEN="$TOKEN" \
  GOOSEDIARY_QUIET=1 \
  python3 "$SERVER" >/dev/null 2>&1 &
SERVER_PID=$!

# Wait for /health
for _ in $(seq 1 30); do
    if curl -fsS "$URL/health" >/dev/null 2>&1; then
        break
    fi
    sleep 0.1
done

mkdir -p "$TMPDIR/samples"
printf '\x89PNG\r\n\x1a\nsync-photo-bytes-abcdef' > "$TMPDIR/samples/sunset.png"
printf '\x00\x00\x00\x18ftypmp42sync-video-bytes-123456' > "$TMPDIR/samples/walk.mp4"

DEV_A="$BIN --dir $TMPDIR/dev_a"
DEV_B="$BIN --dir $TMPDIR/dev_b"

PASS=0
FAIL=0

assert_contains() {
    local name="$1"
    local haystack="$2"
    local needle="$3"
    if printf '%s' "$haystack" | grep -Fq -- "$needle"; then
        echo "  [PASS] $name"
        PASS=$((PASS + 1))
    else
        echo "  [FAIL] $name"
        echo "         expected: $needle"
        echo "         actual:   $haystack"
        FAIL=$((FAIL + 1))
    fi
}

assert_not_contains() {
    local name="$1"
    local haystack="$2"
    local needle="$3"
    if ! printf '%s' "$haystack" | grep -Fq -- "$needle"; then
        echo "  [PASS] $name"
        PASS=$((PASS + 1))
    else
        echo "  [FAIL] $name"
        echo "         expected NOT to contain: $needle"
        echo "         actual:                  $haystack"
        FAIL=$((FAIL + 1))
    fi
}

echo "Running goosediary Phase 2 sync integration tests..."

# SC-01: Server health
HEALTH="$(curl -fsS "$URL/health")"
assert_contains "SC-01 sync server health OK" "$HEALTH" '"status": "ok"'

# SC-02: Device A config + add entry with image & video + sync push
$DEV_A sync config --url "$URL" --token "$TOKEN" >/dev/null
$DEV_A add -t "Synced Trip" -m "Photos and video from Kyoto." --mood happy --tag travel,japan \
  --attach "$TMPDIR/samples/sunset.png" --attach "$TMPDIR/samples/walk.mp4" >/dev/null

OUT="$($DEV_A --json sync)"
assert_contains "SC-02 Device A pushed 1 entry" "$OUT" '"pushed_entries":1'
assert_contains "SC-02 Device A pushed 2 attachments" "$OUT" '"pushed_attachments":2'
assert_contains "SC-02 Device A uploaded 2 media blobs" "$OUT" '"uploaded_media":2'

# SC-03: Auth rejection on wrong token
OUT="$($DEV_B sync --url "$URL" --token "wrong-token" 2>&1)"
assert_contains "SC-03 wrong token rejected with HTTP 401" "$OUT" "HTTP 401"

# SC-04: Device B syncs and receives entry + both media files
$DEV_B sync config --url "$URL" --token "$TOKEN" >/dev/null
OUT="$($DEV_B --json sync)"
assert_contains "SC-04 Device B pulled 1 entry" "$OUT" '"pulled_entries":1'
assert_contains "SC-04 Device B pulled 2 attachments" "$OUT" '"pulled_attachments":2'
assert_contains "SC-04 Device B downloaded 2 media blobs" "$OUT" '"downloaded_media":2'

OUT="$($DEV_B search "Kyoto")"
assert_contains "SC-04 Device B FTS5 search finds synced entry" "$OUT" "Synced Trip"

# Verify byte-for-byte media integrity on Device B
MEDIA_A_PNG="$(find "$TMPDIR/dev_a/media" -name '*.png' | head -n 1)"
MEDIA_B_PNG="$(find "$TMPDIR/dev_b/media" -name '*.png' | head -n 1)"
if cmp -s "$MEDIA_A_PNG" "$MEDIA_B_PNG"; then
    echo "  [PASS] SC-04 downloaded image matches byte-for-byte"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] SC-04 downloaded image mismatch"
    FAIL=$((FAIL + 1))
fi

# SC-05: Bidirectional edit & new entry from Device B -> Device A
sleep 1
$DEV_B edit 1 -t "Synced Trip (Edited on B)" -m "Added dinner notes in Kyoto." --tag "travel,japan,food" >/dev/null
$DEV_B add -t "Created on Device B" -m "Testing multi-device sync." --tag sync >/dev/null
$DEV_B sync >/dev/null

$DEV_A sync >/dev/null
OUT="$($DEV_A list)"
assert_contains "SC-05 Device A received edit from Device B" "$OUT" "Synced Trip (Edited on B)"
assert_contains "SC-05 Device A received new entry from Device B" "$OUT" "Created on Device B"
OUT="$($DEV_A search "dinner")"
assert_contains "SC-05 Device A FTS5 re-indexed synced edit" "$OUT" "Synced Trip (Edited on B)"

# SC-06: Soft-delete tombstone sync from Device A -> Device B
sleep 1
$DEV_A delete 2 >/dev/null
$DEV_A sync >/dev/null
$DEV_B sync >/dev/null

OUT="$($DEV_B list)"
assert_not_contains "SC-06 tombstone hides deleted entry on Device B" "$OUT" "Created on Device B"
OUT="$($DEV_B list --all)"
assert_contains "SC-06 tombstone visible with --all on Device B" "$OUT" "[DELETED]"

# SC-08: Restore on Device A propagates back to Device B
sleep 1
$DEV_A restore 2 >/dev/null
$DEV_A sync >/dev/null
$DEV_B sync >/dev/null
OUT="$($DEV_B list)"
assert_contains "SC-08 restored entry reappears on Device B after sync" "$OUT" "Created on Device B"

# SC-07: Sync status output
OUT="$($DEV_A sync status)"
assert_contains "SC-07 sync status shows configured URL" "$OUT" "$URL"
assert_contains "SC-07 sync status shows auth configured" "$OUT" "(configured)"

echo ""
echo "Sync Results: $PASS passed, $FAIL failed"
[ "$FAIL" -eq 0 ]
