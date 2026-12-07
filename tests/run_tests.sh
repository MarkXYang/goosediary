#!/usr/bin/env bash
# Automated CLI & SQLite3/Media test suite for goosediary (Phase 1)
set -u

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${ROOT_DIR}/build/goosediary"

if [ ! -x "$BIN" ]; then
    echo "FAIL: binary not found at $BIN (run 'make' first)"
    exit 1
fi

TMPDIR="$(mktemp -d /tmp/goosediary_test.XXXXXX)"
trap 'rm -rf "$TMPDIR"' EXIT

DATA_DIR="$TMPDIR/data"
SAMPLES="$TMPDIR/samples"
mkdir -p "$SAMPLES"

# Create deterministic test media files (image, video, generic file)
printf '\x89PNG\r\n\x1a\nfake-png-image-payload-001' > "$SAMPLES/photo.png"
printf '\x00\x00\x00\x18ftypmp42fake-mp4-video-payload-002' > "$SAMPLES/clip.mp4"
printf 'plain text attachment payload 003\n' > "$SAMPLES/notes.txt"

GD="$BIN --dir $DATA_DIR"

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
        echo "         expected to contain: $needle"
        echo "         actual output:       $haystack"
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
        echo "         actual output:           $haystack"
        FAIL=$((FAIL + 1))
    fi
}

assert_eq() {
    local name="$1"
    local actual="$2"
    local expected="$3"
    if [ "$actual" = "$expected" ]; then
        echo "  [PASS] $name"
        PASS=$((PASS + 1))
    else
        echo "  [FAIL] $name (expected '$expected', got '$actual')"
        FAIL=$((FAIL + 1))
    fi
}

echo "Running goosediary test suite..."

# TC-01: Help output
OUT="$($GD help)"
assert_contains "TC-01 help prints usage" "$OUT" "goosediary - Personal Diary CLI"

# TC-02: Add entry with title, body, mood, multiple tags, image & video
OUT="$($GD add -t "Alpine Hike" -m "Reached the summit before noon." --mood happy --tag outdoors --tag travel --attach "$SAMPLES/photo.png" --attach "$SAMPLES/clip.mp4")"
assert_contains "TC-02 add creates entry #1" "$OUT" "Created entry #1"

# TC-03: Add entry via stdin piping & comma-separated tags
OUT="$(printf 'Piped body text about Goose language.\n' | $GD add -t "Goose Notes" --mood focused --tag "coding,goose")"
assert_contains "TC-03 add via stdin creates entry #2" "$OUT" "Created entry #2"

# TC-04: List entries
OUT="$($GD list)"
assert_contains "TC-04 list shows entry #1" "$OUT" "Alpine Hike"
assert_contains "TC-04 list shows entry #2" "$OUT" "Goose Notes"
assert_contains "TC-04 list shows media badge" "$OUT" "[media: 2]"

# TC-05: Filter by tag (case-insensitive)
OUT="$($GD list --tag TRAVEL)"
assert_contains "TC-05 tag filter matches Alpine Hike" "$OUT" "Alpine Hike"
assert_not_contains "TC-05 tag filter excludes Goose Notes" "$OUT" "Goose Notes"

# TC-06: View entry detail with UUID, tags, attachments
OUT="$($GD view 1)"
assert_contains "TC-06 view shows title" "$OUT" "#1  Alpine Hike"
assert_contains "TC-06 view shows UUID" "$OUT" "UUID:"
assert_contains "TC-06 view shows image attachment" "$OUT" "(image) photo.png"
assert_contains "TC-06 view shows video attachment" "$OUT" "(video) clip.mp4"

# TC-07: FTS5 full-text search (body, title, and tag)
OUT="$($GD search "summit")"
assert_contains "TC-07 search matches body term" "$OUT" "Alpine Hike"
OUT="$($GD search "goose")"
assert_contains "TC-07 search matches tag/title term" "$OUT" "Goose Notes"

# TC-08: Edit entry and verify FTS5 re-indexing
OUT="$($GD edit 2 -t "Goose Diary Dev" -m "Updated body mentioning PostgreSQL sync." --tag "coding,sqlite")"
assert_contains "TC-08 edit updates entry #2" "$OUT" "Updated entry #2"
OUT="$($GD search "PostgreSQL")"
assert_contains "TC-08 FTS5 finds updated text" "$OUT" "Goose Diary Dev"
OUT="$($GD search "Piped")"
assert_contains "TC-08 FTS5 drops old text" "$OUT" "No entries found."

# TC-09: Attach media & SHA-256 deduplication
OUT="$($GD attach 2 "$SAMPLES/photo.png" "$SAMPLES/notes.txt")"
assert_contains "TC-09 attach duplicate image succeeds" "$OUT" "(image) photo.png"
assert_contains "TC-09 attach generic file succeeds" "$OUT" "(file) notes.txt"
BLOB_COUNT="$(ls -1 "$DATA_DIR/media" | wc -l | tr -d ' ')"
assert_eq "TC-09 SHA-256 deduplicates identical media blobs (3 files on disk for 4 attachments)" "$BLOB_COUNT" "3"

# TC-10: Media listing
OUT="$($GD media 1)"
assert_contains "TC-10 media list for entry 1 includes photo.png" "$OUT" "photo.png"
assert_not_contains "TC-10 media list for entry 1 excludes notes.txt" "$OUT" "notes.txt"

# TC-11: Markdown export
OUT="$($GD export 1)"
assert_contains "TC-11 export includes H1 title" "$OUT" "# Alpine Hike"
assert_contains "TC-11 export includes image markdown" "$OUT" "![photo.png](media/"
assert_contains "TC-11 export includes video link" "$OUT" "[clip.mp4](media/"

# TC-12: JSON output & stats
OUT="$($GD --json stats)"
assert_contains "TC-12 json stats has entries=2" "$OUT" '"entries":2'
assert_contains "TC-12 json stats has images=2" "$OUT" '"images":2'
assert_contains "TC-12 json stats has videos=1" "$OUT" '"videos":1'

# TC-13: Remove attachment (soft-delete)
OUT="$($GD rm-media 4)"
assert_contains "TC-13 rm-media removes attachment #4" "$OUT" "Removed attachment #4"
OUT="$($GD media 2)"
assert_not_contains "TC-13 removed attachment hidden from media list" "$OUT" "notes.txt"

# TC-14: Soft-delete entry (tombstone), trash bin & restore
OUT="$($GD delete 1)"
assert_contains "TC-14 soft delete reports tombstone" "$OUT" "soft-delete tombstone"
OUT="$($GD list)"
assert_not_contains "TC-14 soft-deleted entry hidden from list" "$OUT" "Alpine Hike"
OUT="$($GD search "summit")"
assert_contains "TC-14 soft-deleted entry removed from FTS5" "$OUT" "No entries found."
OUT="$($GD trash)"
assert_contains "TC-14 trash lists soft-deleted entry" "$OUT" "Alpine Hike"
OUT="$($GD list --all)"
assert_contains "TC-14 soft-deleted entry visible with --all" "$OUT" "[DELETED]"

# TC-17: Restore from Trash & verify FTS5 re-index
OUT="$($GD restore 1)"
assert_contains "TC-17 restore recovers entry #1" "$OUT" "Restored entry #1"
OUT="$($GD list)"
assert_contains "TC-17 restored entry visible in list" "$OUT" "Alpine Hike"
OUT="$($GD search "summit")"
assert_contains "TC-17 restored entry searchable in FTS5" "$OUT" "Alpine Hike"
OUT="$($GD trash)"
assert_contains "TC-17 trash is now empty" "$OUT" "No entries found."

# TC-15: Hard-delete entry
OUT="$($GD delete 1 --hard)"
assert_contains "TC-15 hard delete succeeds" "$OUT" "Permanently deleted entry #1"
OUT="$($GD list --all)"
assert_not_contains "TC-15 hard-deleted entry gone from --all" "$OUT" "Alpine Hike"

# TC-16: Error handling for invalid IDs / missing files
OUT="$($GD view 999 2>&1)"
assert_contains "TC-16 view non-existent entry reports error" "$OUT" "entry not found"
OUT="$($GD attach 2 "$SAMPLES/does_not_exist.jpg" 2>&1)"
assert_contains "TC-16 attach missing file reports error" "$OUT" "cannot open file"

echo ""
echo "Results: $PASS passed, $FAIL failed"
[ "$FAIL" -eq 0 ]
