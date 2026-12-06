-- goosediary Private Cloud Sync Server — PostgreSQL Schema

CREATE TABLE IF NOT EXISTS entries (
    uuid        TEXT PRIMARY KEY,
    title       TEXT NOT NULL DEFAULT '',
    body        TEXT NOT NULL DEFAULT '',
    mood        TEXT NOT NULL DEFAULT '',
    tags_json   TEXT NOT NULL DEFAULT '[]',
    created_at  BIGINT NOT NULL,
    updated_at  BIGINT NOT NULL,
    deleted_at  BIGINT DEFAULT NULL
);

CREATE TABLE IF NOT EXISTS attachments (
    uuid          TEXT PRIMARY KEY,
    entry_uuid    TEXT NOT NULL REFERENCES entries(uuid) ON DELETE CASCADE,
    kind          TEXT NOT NULL,
    mime_type     TEXT NOT NULL,
    original_name TEXT NOT NULL,
    sha256        TEXT NOT NULL,
    storage_rel   TEXT NOT NULL,
    size_bytes    BIGINT NOT NULL,
    cloud_key     TEXT NOT NULL DEFAULT '',
    created_at    BIGINT NOT NULL,
    updated_at    BIGINT NOT NULL,
    deleted_at    BIGINT DEFAULT NULL
);

CREATE INDEX IF NOT EXISTS idx_entries_updated_at ON entries (updated_at DESC);
CREATE INDEX IF NOT EXISTS idx_attachments_entry_uuid ON attachments (entry_uuid);
CREATE INDEX IF NOT EXISTS idx_attachments_updated_at ON attachments (updated_at DESC);
CREATE INDEX IF NOT EXISTS idx_attachments_sha256 ON attachments (sha256);
