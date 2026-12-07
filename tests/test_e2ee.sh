#!/usr/bin/env bash
# Phase 5 End-to-End Encryption (GDE1) integration test for goosediary
set -u

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${ROOT_DIR}/build/goosediary"
SERVER="${ROOT_DIR}/server/sync_server.py"

TMPDIR="$(mktemp -d /tmp/goosediary_e2ee_test.XXXXXX)"
SERVER_PID=""
cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill "$SERVER_PID" 2>/dev/null || true
        wait "$SERVER_PID" 2>/dev/null || true
    fi
    rm -rf "$TMPDIR"
}
trap cleanup EXIT

PORT=18944
TOKEN="e2ee-sync-token"
URL="http://127.0.0.1:${PORT}"
PASSPHRASE="my-ultra-secret-diary-passphrase"

HOST=127.0.0.1 PORT=$PORT \
  DATABASE_URL="sqlite:///$TMPDIR/server/sync.db" \
  MEDIA_BACKEND=local \
  MEDIA_DIR="$TMPDIR/server/media" \
  GOOSEDIARY_TOKEN="$TOKEN" \
  GOOSEDIARY_QUIET=1 \
  python3 "$SERVER" >/dev/null 2>&1 &
SERVER_PID=$!

for _ in $(seq 1 30); do
    if curl -fsS "$URL/health" >/dev/null 2>&1; then break; fi
    sleep 0.1
done

mkdir -p "$TMPDIR/samples"
printf '\x89PNG\r\n\x1a\nPRIVATE-PHOTO-PLAINTEXT-MARKER' > "$TMPDIR/samples/secret.png"

DEV_A="$BIN --dir $TMPDIR/dev_a"
DEV_B="$BIN --dir $TMPDIR/dev_b"

PASS=0
FAIL=0

assert_contains() {
    local name="$1" haystack="$2" needle="$3"
    if printf '%s' "$haystack" | grep -Fq -- "$needle"; then
        echo "  [PASS] $name"
        PASS=$((PASS + 1))
    else
        echo "  [FAIL] $name (expected '$needle' in '$haystack')"
        FAIL=$((FAIL + 1))
    fi
}

assert_not_contains() {
    local name="$1" haystack="$2" needle="$3"
    if ! printf '%s' "$haystack" | grep -Fq -- "$needle"; then
        echo "  [PASS] $name"
        PASS=$((PASS + 1))
    else
        echo "  [FAIL] $name (expected NOT to contain '$needle')"
        FAIL=$((FAIL + 1))
    fi
}

echo "Running goosediary Phase 5 E2EE integration tests..."

# E2E-01: Configure Device A with E2EE passphrase & push encrypted entry + photo
$DEV_A sync config --url "$URL" --token "$TOKEN" --key "$PASSPHRASE" >/dev/null
OUT="$($DEV_A sync status)"
assert_contains "E2E-01 sync status reports E2EE enabled" "$OUT" "(enabled - AES-256-CTR + HMAC)"

$DEV_A add -t "Top Secret Journal" -m "Super private thoughts about project X." --mood calm --tag private,e2ee \
  --attach "$TMPDIR/samples/secret.png" >/dev/null

OUT="$($DEV_A --json sync)"
assert_contains "E2E-01 Device A pushed 1 encrypted entry" "$OUT" '"pushed_entries":1'
assert_contains "E2E-01 Device A uploaded 1 encrypted media blob" "$OUT" '"uploaded_media":1'

# E2E-02: Zero-knowledge server check — server MUST NOT contain plaintext text or image bytes
PULL_RAW="$(curl -fsS -H "Authorization: Bearer $TOKEN" "$URL/api/v1/sync/pull?since=0")"
assert_contains "E2E-02 server stores GDE1 ciphertext" "$PULL_RAW" "GDE1:"
assert_not_contains "E2E-02 server has NO plaintext title" "$PULL_RAW" "Top Secret Journal"
assert_not_contains "E2E-02 server has NO plaintext body" "$PULL_RAW" "project X"

SRV_MEDIA="$(find "$TMPDIR/server/media" -type f | head -n 1)"
HDR="$(head -c 4 "$SRV_MEDIA")"
if [ "$HDR" = "GDE1" ] && ! grep -qa "PRIVATE-PHOTO-PLAINTEXT-MARKER" "$SRV_MEDIA"; then
    echo "  [PASS] E2E-02 server media blob is GDE1-encrypted (no plaintext marker)"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] E2E-02 server media blob not encrypted!"
    FAIL=$((FAIL + 1))
fi

# E2E-03: Device B with WRONG passphrase fails cleanly
$DEV_B sync config --url "$URL" --token "$TOKEN" --key "wrong-passphrase" >/dev/null
OUT="$($DEV_B sync 2>&1)"
assert_contains "E2E-03 wrong passphrase rejected by HMAC verification" "$OUT" "decryption failed"

# E2E-04: Device B with CORRECT passphrase decrypts entry, tags, FTS5, and photo byte-for-byte
$DEV_B sync config --key "$PASSPHRASE" >/dev/null
OUT="$($DEV_B --json sync)"
assert_contains "E2E-04 Device B decrypted 1 entry" "$OUT" '"pulled_entries":1'
assert_contains "E2E-04 Device B downloaded & decrypted 1 media blob" "$OUT" '"downloaded_media":1'

OUT="$($DEV_B search "project")"
assert_contains "E2E-04 Device B FTS5 search works on decrypted entry" "$OUT" "Top Secret Journal"

MEDIA_B="$(find "$TMPDIR/dev_b/media" -name '*.png' | head -n 1)"
if cmp -s "$TMPDIR/samples/secret.png" "$MEDIA_B"; then
    echo "  [PASS] E2E-04 decrypted photo on Device B matches original byte-for-byte"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] E2E-04 decrypted photo mismatch"
    FAIL=$((FAIL + 1))
fi

echo ""
echo "E2EE Results: $PASS passed, $FAIL failed"
[ "$FAIL" -eq 0 ]
