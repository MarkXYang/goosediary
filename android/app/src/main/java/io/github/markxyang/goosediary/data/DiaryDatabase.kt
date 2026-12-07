package io.github.markxyang.goosediary.data

import android.content.ContentValues
import android.content.Context
import android.database.sqlite.SQLiteDatabase
import android.database.sqlite.SQLiteOpenHelper
import android.net.Uri
import android.provider.OpenableColumns
import java.io.File
import java.io.FileOutputStream
import java.security.MessageDigest
import java.util.UUID

/**
 * Offline-first SQLite3 database + content-addressed media store for GooseDiary Android.
 * Uses the exact same schema & sync semantics as the Goose Desktop CLI/GUI and PostgreSQL sync server.
 */
class DiaryDatabase(private val context: Context) :
    SQLiteOpenHelper(context, "diary.db", null, 1) {

    val mediaDir: File = File(context.filesDir, "media").apply { mkdirs() }

    override fun onConfigure(db: SQLiteDatabase) {
        super.onConfigure(db)
        db.setForeignKeyConstraintsEnabled(true)
        db.enableWriteAheadLogging()
    }

    override fun onCreate(db: SQLiteDatabase) {
        db.execSQL(
            """
            CREATE TABLE IF NOT EXISTS entries (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                uuid        TEXT NOT NULL UNIQUE,
                title       TEXT NOT NULL DEFAULT '',
                body        TEXT NOT NULL DEFAULT '',
                mood        TEXT NOT NULL DEFAULT '',
                created_at  INTEGER NOT NULL,
                updated_at  INTEGER NOT NULL,
                deleted_at  INTEGER DEFAULT NULL
            );
            """.trimIndent()
        )
        db.execSQL(
            """
            CREATE TABLE IF NOT EXISTS tags (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                name        TEXT NOT NULL UNIQUE COLLATE NOCASE
            );
            """.trimIndent()
        )
        db.execSQL(
            """
            CREATE TABLE IF NOT EXISTS entry_tags (
                entry_id    INTEGER NOT NULL REFERENCES entries(id) ON DELETE CASCADE,
                tag_id      INTEGER NOT NULL REFERENCES tags(id) ON DELETE CASCADE,
                PRIMARY KEY (entry_id, tag_id)
            );
            """.trimIndent()
        )
        db.execSQL(
            """
            CREATE TABLE IF NOT EXISTS attachments (
                id            INTEGER PRIMARY KEY AUTOINCREMENT,
                uuid          TEXT NOT NULL UNIQUE,
                entry_id      INTEGER NOT NULL REFERENCES entries(id) ON DELETE CASCADE,
                kind          TEXT NOT NULL,
                mime_type     TEXT NOT NULL,
                original_name TEXT NOT NULL,
                sha256        TEXT NOT NULL,
                storage_rel   TEXT NOT NULL,
                size_bytes    INTEGER NOT NULL,
                cloud_key     TEXT NOT NULL DEFAULT '',
                created_at    INTEGER NOT NULL,
                deleted_at    INTEGER DEFAULT NULL
            );
            """.trimIndent()
        )
        db.execSQL("CREATE INDEX IF NOT EXISTS idx_entries_updated ON entries(updated_at DESC);")
        db.execSQL("CREATE INDEX IF NOT EXISTS idx_attachments_entry ON attachments(entry_id);")
        db.execSQL(
            """
            CREATE TABLE IF NOT EXISTS sync_state (
                key   TEXT PRIMARY KEY,
                value TEXT NOT NULL
            );
            """.trimIndent()
        )
    }

    override fun onUpgrade(db: SQLiteDatabase, oldVersion: Int, newVersion: Int) {
        // Initial version
    }

    private fun nowSec(): Long = System.currentTimeMillis() / 1000L

    fun resolveMediaFile(storageRel: String): File = File(context.filesDir, storageRel)

    // ---- Entry CRUD ----

    fun createEntry(title: String, body: String, mood: String, tagsCsv: String): Long {
        val now = nowSec()
        val cv = ContentValues().apply {
            put("uuid", UUID.randomUUID().toString())
            put("title", title)
            put("body", body)
            put("mood", mood)
            put("created_at", now)
            put("updated_at", now)
        }
        val db = writableDatabase
        val id = db.insert("entries", null, cv)
        if (id > 0) setTags(db, id, parseTags(tagsCsv))
        return id
    }

    fun updateEntry(id: Long, title: String, body: String, mood: String, tagsCsv: String): Boolean {
        val now = nowSec()
        val cv = ContentValues().apply {
            put("title", title)
            put("body", body)
            put("mood", mood)
            put("updated_at", now)
        }
        val db = writableDatabase
        val rows = db.update("entries", cv, "id = ? AND deleted_at IS NULL", arrayOf(id.toString()))
        if (rows > 0) {
            setTags(db, id, parseTags(tagsCsv))
            return true
        }
        return false
    }

    fun softDeleteEntry(id: Long): Boolean {
        val now = nowSec()
        val cv = ContentValues().apply {
            put("deleted_at", now)
            put("updated_at", now)
        }
        return writableDatabase.update("entries", cv, "id = ? AND deleted_at IS NULL", arrayOf(id.toString())) > 0
    }

    fun restoreEntry(id: Long): Boolean {
        val now = nowSec()
        val cv = ContentValues().apply {
            putNull("deleted_at")
            put("updated_at", now)
        }
        return writableDatabase.update("entries", cv, "id = ? AND deleted_at IS NOT NULL", arrayOf(id.toString())) > 0
    }

    fun hardDeleteEntry(id: Long): Boolean {
        return writableDatabase.delete("entries", "id = ?", arrayOf(id.toString())) > 0
    }

    fun listTrashEntries(): List<DiaryEntry> {
        val db = readableDatabase
        val out = mutableListOf<DiaryEntry>()
        db.rawQuery(
            """
            SELECT e.id, e.uuid, e.title, e.body, e.mood, e.created_at, e.updated_at, e.deleted_at,
                   (SELECT COUNT(*) FROM attachments a WHERE a.entry_id = e.id AND a.deleted_at IS NULL)
            FROM entries e
            WHERE e.deleted_at IS NOT NULL
            ORDER BY e.deleted_at DESC, e.id DESC
            LIMIT 200
            """.trimIndent(),
            null
        ).use { c ->
            while (c.moveToNext()) {
                val id = c.getLong(0)
                out.add(
                    DiaryEntry(
                        id = id,
                        uuid = c.getString(1),
                        title = c.getString(2),
                        body = c.getString(3),
                        mood = c.getString(4),
                        tags = getTags(db, id),
                        createdAt = c.getLong(5),
                        updatedAt = c.getLong(6),
                        deletedAt = if (c.isNull(7)) null else c.getLong(7),
                        attachmentCount = c.getInt(8)
                    )
                )
            }
        }
        return out
    }

    fun listEntries(query: String = ""): List<DiaryEntry> {
        val db = readableDatabase
        val q = query.trim()
        val cursor = if (q.isEmpty()) {
            db.rawQuery(
                """
                SELECT e.id, e.uuid, e.title, e.body, e.mood, e.created_at, e.updated_at, e.deleted_at,
                       (SELECT COUNT(*) FROM attachments a WHERE a.entry_id = e.id AND a.deleted_at IS NULL)
                FROM entries e
                WHERE e.deleted_at IS NULL
                ORDER BY e.created_at DESC, e.id DESC
                LIMIT 200
                """.trimIndent(),
                null
            )
        } else {
            val like = "%$q%"
            db.rawQuery(
                """
                SELECT DISTINCT e.id, e.uuid, e.title, e.body, e.mood, e.created_at, e.updated_at, e.deleted_at,
                       (SELECT COUNT(*) FROM attachments a WHERE a.entry_id = e.id AND a.deleted_at IS NULL)
                FROM entries e
                LEFT JOIN entry_tags et ON et.entry_id = e.id
                LEFT JOIN tags t ON t.id = et.tag_id
                WHERE e.deleted_at IS NULL
                  AND (e.title LIKE ? OR e.body LIKE ? OR e.mood LIKE ? OR t.name LIKE ?)
                ORDER BY e.created_at DESC, e.id DESC
                LIMIT 200
                """.trimIndent(),
                arrayOf(like, like, like, like)
            )
        }

        val out = mutableListOf<DiaryEntry>()
        cursor.use { c ->
            while (c.moveToNext()) {
                val id = c.getLong(0)
                out.add(
                    DiaryEntry(
                        id = id,
                        uuid = c.getString(1),
                        title = c.getString(2),
                        body = c.getString(3),
                        mood = c.getString(4),
                        tags = getTags(db, id),
                        createdAt = c.getLong(5),
                        updatedAt = c.getLong(6),
                        deletedAt = if (c.isNull(7)) null else c.getLong(7),
                        attachmentCount = c.getInt(8)
                    )
                )
            }
        }
        return out
    }

    fun getEntry(id: Long): DiaryEntry? {
        val db = readableDatabase
        val cursor = db.rawQuery(
            "SELECT id, uuid, title, body, mood, created_at, updated_at, deleted_at FROM entries WHERE id = ?",
            arrayOf(id.toString())
        )
        cursor.use { c ->
            if (!c.moveToNext()) return null
            val uuid = c.getString(1)
            val atts = getAttachmentsForEntry(db, id, uuid)
            return DiaryEntry(
                id = id,
                uuid = uuid,
                title = c.getString(2),
                body = c.getString(3),
                mood = c.getString(4),
                tags = getTags(db, id),
                createdAt = c.getLong(5),
                updatedAt = c.getLong(6),
                deletedAt = if (c.isNull(7)) null else c.getLong(7),
                attachments = atts,
                attachmentCount = atts.size
            )
        }
    }

    // ---- Media / Attachments ----

    fun attachFromUri(entryId: Long, uri: Uri): DiaryAttachment? {
        val cr = context.contentResolver
        val mime = cr.getType(uri) ?: "application/octet-stream"
        var origName = "media"
        cr.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) {
                val idx = c.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                if (idx >= 0) origName = c.getString(idx) ?: origName
            }
        }

        val ext = guessExtension(origName, mime)
        val kind = when {
            mime.startsWith("image/") -> "image"
            mime.startsWith("video/") -> "video"
            ext in setOf("jpg", "jpeg", "png", "gif", "webp", "heic", "avif") -> "image"
            ext in setOf("mp4", "m4v", "mov", "mkv", "webm", "avi", "3gp") -> "video"
            else -> "file"
        }

        // Stream to temp file while computing SHA-256
        val tmpFile = File(mediaDir, ".tmp_${System.nanoTime()}")
        val digest = MessageDigest.getInstance("SHA-256")
        var totalBytes = 0L
        cr.openInputStream(uri)?.use { input ->
            FileOutputStream(tmpFile).use { output ->
                val buf = ByteArray(65536)
                while (true) {
                    val n = input.read(buf)
                    if (n <= 0) break
                    digest.update(buf, 0, n)
                    output.write(buf, 0, n)
                    totalBytes += n
                }
            }
        } ?: return null

        val sha = digest.digest().joinToString("") { "%02x".format(it) }
        val finalFile = File(mediaDir, "$sha.$ext")
        if (finalFile.exists()) {
            tmpFile.delete() // Deduplicated!
        } else {
            tmpFile.renameTo(finalFile)
        }

        val storageRel = "media/$sha.$ext"
        val attUuid = UUID.randomUUID().toString()
        val now = nowSec()
        val cv = ContentValues().apply {
            put("uuid", attUuid)
            put("entry_id", entryId)
            put("kind", kind)
            put("mime_type", mime)
            put("original_name", origName)
            put("sha256", sha)
            put("storage_rel", storageRel)
            put("size_bytes", totalBytes)
            put("cloud_key", "")
            put("created_at", now)
        }
        val db = writableDatabase
        val attId = db.insert("attachments", null, cv)
        if (attId < 0) return null

        val entryUuid = getEntryUuid(db, entryId) ?: ""
        return DiaryAttachment(
            id = attId,
            uuid = attUuid,
            entryId = entryId,
            entryUuid = entryUuid,
            kind = kind,
            mimeType = mime,
            originalName = origName,
            sha256 = sha,
            storageRel = storageRel,
            sizeBytes = totalBytes,
            cloudKey = "",
            createdAt = now
        )
    }

    fun softDeleteAttachment(attId: Long): Boolean {
        val cv = ContentValues().apply { put("deleted_at", nowSec()) }
        return writableDatabase.update("attachments", cv, "id = ? AND deleted_at IS NULL", arrayOf(attId.toString())) > 0
    }

    // ---- Sync State & Sync Export/Upsert ----

    fun getSyncConfig(): SyncConfig {
        val url = getSyncState("remote_url") ?: ""
        val tok = getSyncState("auth_token") ?: ""
        val ekey = getSyncState("enc_key") ?: ""
        val last = getSyncState("last_sync_at")?.toLongOrNull() ?: 0L
        return SyncConfig(url, tok, ekey, last)
    }

    fun saveSyncConfig(url: String, token: String, encKey: String) {
        setSyncState("remote_url", url.trim().trimEnd('/'))
        setSyncState("auth_token", token)
        setSyncState("enc_key", encKey)
    }

    fun setLastSyncAt(epoch: Long) {
        setSyncState("last_sync_at", epoch.toString())
    }

    fun exportEntriesSince(since: Long): List<DiaryEntry> {
        val db = readableDatabase
        val out = mutableListOf<DiaryEntry>()
        db.rawQuery(
            "SELECT id, uuid, title, body, mood, created_at, updated_at, deleted_at FROM entries WHERE updated_at >= ? ORDER BY updated_at ASC",
            arrayOf(since.toString())
        ).use { c ->
            while (c.moveToNext()) {
                val id = c.getLong(0)
                out.add(
                    DiaryEntry(
                        id = id,
                        uuid = c.getString(1),
                        title = c.getString(2),
                        body = c.getString(3),
                        mood = c.getString(4),
                        tags = getTags(db, id),
                        createdAt = c.getLong(5),
                        updatedAt = c.getLong(6),
                        deletedAt = if (c.isNull(7)) null else c.getLong(7)
                    )
                )
            }
        }
        return out
    }

    fun exportAttachmentsSince(since: Long): List<DiaryAttachment> {
        val db = readableDatabase
        val out = mutableListOf<DiaryAttachment>()
        db.rawQuery(
            """
            SELECT a.id, a.uuid, a.entry_id, e.uuid, a.kind, a.mime_type, a.original_name,
                   a.sha256, a.storage_rel, a.size_bytes, a.cloud_key, a.created_at, a.deleted_at
            FROM attachments a JOIN entries e ON e.id = a.entry_id
            WHERE COALESCE(a.deleted_at, a.created_at) >= ?
            ORDER BY a.id ASC
            """.trimIndent(),
            arrayOf(since.toString())
        ).use { c ->
            while (c.moveToNext()) {
                out.add(
                    DiaryAttachment(
                        id = c.getLong(0),
                        uuid = c.getString(1),
                        entryId = c.getLong(2),
                        entryUuid = c.getString(3),
                        kind = c.getString(4),
                        mimeType = c.getString(5),
                        originalName = c.getString(6),
                        sha256 = c.getString(7),
                        storageRel = c.getString(8),
                        sizeBytes = c.getLong(9),
                        cloudKey = c.getString(10),
                        createdAt = c.getLong(11),
                        deletedAt = if (c.isNull(12)) null else c.getLong(12)
                    )
                )
            }
        }
        return out
    }

    fun upsertEntryFromSync(entry: DiaryEntry) {
        val db = writableDatabase
        var existingId: Long? = null
        var existingUpd = -1L
        db.rawQuery("SELECT id, updated_at FROM entries WHERE uuid = ?", arrayOf(entry.uuid)).use { c ->
            if (c.moveToFirst()) {
                existingId = c.getLong(0)
                existingUpd = c.getLong(1)
            }
        }
        if (existingId != null && existingUpd > entry.updatedAt) return

        val cv = ContentValues().apply {
            put("title", entry.title)
            put("body", entry.body)
            put("mood", entry.mood)
            put("updated_at", entry.updatedAt)
            if (entry.deletedAt != null) put("deleted_at", entry.deletedAt) else putNull("deleted_at")
        }
        val entryId = if (existingId == null) {
            cv.put("uuid", entry.uuid)
            cv.put("created_at", entry.createdAt)
            db.insert("entries", null, cv)
        } else {
            db.update("entries", cv, "id = ?", arrayOf(existingId.toString()))
            existingId!!
        }
        if (entryId > 0) setTags(db, entryId, entry.tags)
    }

    fun upsertAttachmentFromSync(att: DiaryAttachment) {
        val db = writableDatabase
        var entryId: Long? = null
        db.rawQuery("SELECT id FROM entries WHERE uuid = ?", arrayOf(att.entryUuid)).use { c ->
            if (c.moveToFirst()) entryId = c.getLong(0)
        }
        val eid = entryId ?: return

        var exists = false
        db.rawQuery("SELECT 1 FROM attachments WHERE uuid = ?", arrayOf(att.uuid)).use { c ->
            exists = c.moveToFirst()
        }
        if (!exists) {
            val cv = ContentValues().apply {
                put("uuid", att.uuid)
                put("entry_id", eid)
                put("kind", att.kind)
                put("mime_type", att.mimeType)
                put("original_name", att.originalName)
                put("sha256", att.sha256)
                put("storage_rel", att.storageRel)
                put("size_bytes", att.sizeBytes)
                put("cloud_key", att.cloudKey)
                put("created_at", att.createdAt)
                if (att.deletedAt != null) put("deleted_at", att.deletedAt) else putNull("deleted_at")
            }
            db.insert("attachments", null, cv)
        } else {
            val cv = ContentValues().apply {
                put("cloud_key", att.cloudKey)
                if (att.deletedAt != null) put("deleted_at", att.deletedAt) else putNull("deleted_at")
            }
            db.update("attachments", cv, "uuid = ?", arrayOf(att.uuid))
        }
    }

    // ---- Internal helpers ----

    private fun getSyncState(key: String): String? {
        readableDatabase.rawQuery("SELECT value FROM sync_state WHERE key = ?", arrayOf(key)).use { c ->
            return if (c.moveToFirst()) c.getString(0) else null
        }
    }

    private fun setSyncState(key: String, value: String) {
        val cv = ContentValues().apply {
            put("key", key)
            put("value", value)
        }
        writableDatabase.insertWithOnConflict("sync_state", null, cv, SQLiteDatabase.CONFLICT_REPLACE)
    }

    private fun getEntryUuid(db: SQLiteDatabase, entryId: Long): String? {
        db.rawQuery("SELECT uuid FROM entries WHERE id = ?", arrayOf(entryId.toString())).use { c ->
            return if (c.moveToFirst()) c.getString(0) else null
        }
    }

    private fun parseTags(csv: String): List<String> =
        csv.split(",").map { it.trim().lowercase() }.filter { it.isNotEmpty() }.distinct()

    private fun getTags(db: SQLiteDatabase, entryId: Long): List<String> {
        val list = mutableListOf<String>()
        db.rawQuery(
            "SELECT t.name FROM entry_tags et JOIN tags t ON t.id = et.tag_id WHERE et.entry_id = ? ORDER BY t.name",
            arrayOf(entryId.toString())
        ).use { c ->
            while (c.moveToNext()) list.add(c.getString(0))
        }
        return list
    }

    private fun setTags(db: SQLiteDatabase, entryId: Long, tags: List<String>) {
        db.delete("entry_tags", "entry_id = ?", arrayOf(entryId.toString()))
        for (tag in tags) {
            val clean = tag.trim().lowercase()
            if (clean.isEmpty()) continue
            db.execSQL("INSERT OR IGNORE INTO tags(name) VALUES(?)", arrayOf(clean))
            db.execSQL(
                "INSERT OR IGNORE INTO entry_tags(entry_id, tag_id) SELECT ?, id FROM tags WHERE name = ?",
                arrayOf(entryId, clean)
            )
        }
    }

    private fun getAttachmentsForEntry(db: SQLiteDatabase, entryId: Long, entryUuid: String): List<DiaryAttachment> {
        val list = mutableListOf<DiaryAttachment>()
        db.rawQuery(
            """
            SELECT id, uuid, kind, mime_type, original_name, sha256, storage_rel, size_bytes, cloud_key, created_at
            FROM attachments WHERE entry_id = ? AND deleted_at IS NULL ORDER BY id ASC
            """.trimIndent(),
            arrayOf(entryId.toString())
        ).use { c ->
            while (c.moveToNext()) {
                list.add(
                    DiaryAttachment(
                        id = c.getLong(0),
                        uuid = c.getString(1),
                        entryId = entryId,
                        entryUuid = entryUuid,
                        kind = c.getString(2),
                        mimeType = c.getString(3),
                        originalName = c.getString(4),
                        sha256 = c.getString(5),
                        storageRel = c.getString(6),
                        sizeBytes = c.getLong(7),
                        cloudKey = c.getString(8),
                        createdAt = c.getLong(9)
                    )
                )
            }
        }
        return list
    }

    private fun guessExtension(name: String, mime: String): String {
        val dot = name.lastIndexOf('.')
        if (dot >= 0 && dot + 1 < name.length) {
            val e = name.substring(dot + 1).lowercase()
            if (e.length in 1..8 && e.all { it.isLetterOrDigit() }) return e
        }
        return when (mime.lowercase()) {
            "image/jpeg" -> "jpg"
            "image/png" -> "png"
            "image/webp" -> "webp"
            "image/gif" -> "gif"
            "video/mp4" -> "mp4"
            "video/webm" -> "webm"
            "video/quicktime" -> "mov"
            else -> "bin"
        }
    }
}
