package io.github.markxyang.goosediary.data

import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.net.HttpURLConnection
import java.net.URL

/**
 * Bidirectional sync client speaking the exact Phase 2 goosediary REST protocol.
 * Compatible with server/sync_server.py (PostgreSQL or SQLite + local disk / S3 / Google Cloud Storage).
 */
class SyncClient(private val db: DiaryDatabase) {

    fun syncNow(fullSync: Boolean = false): SyncResult {
        val cfg = db.getSyncConfig()
        val baseUrl = cfg.remoteUrl.trim().trimEnd('/')
        if (baseUrl.isEmpty()) {
            return SyncResult(false, "Configure Sync Server URL in Settings first.")
        }
        val token = cfg.authToken
        val encKey = cfg.encKey
        val useE2ee = encKey.isNotEmpty()
        val since = if (fullSync) 0L else cfg.lastSyncAt

        return try {
            val localEntries = db.exportEntriesSince(since)
            val localAtts = db.exportAttachmentsSince(since)

            // 1. Upload any missing local media blobs (encrypted if E2EE enabled)
            var uploadedMedia = 0
            for (att in localAtts) {
                if (att.deletedAt != null || att.sha256.length != 64) continue
                val file = db.resolveMediaFile(att.storageRel)
                if (!file.exists()) continue

                val headCode = httpHead("$baseUrl/api/v1/media/${att.sha256}", token)
                if (headCode == 404) {
                    val ext = att.storageRel.substringAfterLast('.', "bin")
                    val putCode = if (useE2ee) {
                        val encBytes = E2eeCrypto.encryptBytes(file.readBytes(), encKey)
                        httpPutBytes("$baseUrl/api/v1/media/${att.sha256}?ext=$ext", token, encBytes)
                    } else {
                        httpPutFile("$baseUrl/api/v1/media/${att.sha256}?ext=$ext", token, file)
                    }
                    if (putCode != 200) {
                        return SyncResult(false, "Media upload failed (HTTP $putCode)")
                    }
                    uploadedMedia++
                } else if (headCode != 200) {
                    return SyncResult(false, "Media check failed (HTTP $headCode)")
                }
            }

            // 2. Push metadata JSON (encrypt entry fields into GDE1:<base64> if E2EE enabled)
            val payload = JSONObject().apply {
                put("entries", JSONArray().apply {
                    for (e in localEntries) {
                        put(JSONObject().apply {
                            put("uuid", e.uuid)
                            if (useE2ee) {
                                val inner = JSONObject().apply {
                                    put("title", e.title)
                                    put("body", e.body)
                                    put("mood", e.mood)
                                    put("tags", JSONArray(e.tags))
                                }.toString()
                                put("title", E2eeCrypto.encryptText(inner, encKey))
                                put("body", "")
                                put("mood", "")
                                put("tags", JSONArray())
                            } else {
                                put("title", e.title)
                                put("body", e.body)
                                put("mood", e.mood)
                                put("tags", JSONArray(e.tags))
                            }
                            put("created_at", e.createdAt)
                            put("updated_at", e.updatedAt)
                            put("deleted_at", e.deletedAt ?: JSONObject.NULL)
                        })
                    }
                })
                put("attachments", JSONArray().apply {
                    for (a in localAtts) {
                        val upd = a.deletedAt ?: a.createdAt
                        put(JSONObject().apply {
                            put("uuid", a.uuid)
                            put("entry_uuid", a.entryUuid)
                            put("kind", a.kind)
                            put("mime_type", a.mimeType)
                            put("original_name", a.originalName)
                            put("sha256", a.sha256)
                            put("storage_rel", a.storageRel)
                            put("size_bytes", a.sizeBytes)
                            put("cloud_key", a.cloudKey)
                            put("created_at", a.createdAt)
                            put("updated_at", upd)
                            put("deleted_at", a.deletedAt ?: JSONObject.NULL)
                        })
                    }
                })
            }

            val (pushCode, pushBody) = httpPostJson("$baseUrl/api/v1/sync/push", token, payload.toString())
            if (pushCode != 200) {
                return SyncResult(false, "Sync push failed (HTTP $pushCode)")
            }
            val pushJson = JSONObject(pushBody)
            val pushedEntries = pushJson.optInt("applied_entries", 0)

            // 3. Pull remote changes since lastSyncAt
            val (pullCode, pullBody) = httpGet("$baseUrl/api/v1/sync/pull?since=$since", token)
            if (pullCode != 200) {
                return SyncResult(false, "Sync pull failed (HTTP $pullCode)")
            }
            val pullJson = JSONObject(pullBody)
            val serverTime = pullJson.optLong("server_time", 0L)

            val entriesArr = pullJson.optJSONArray("entries") ?: JSONArray()
            for (i in 0 until entriesArr.length()) {
                val o = entriesArr.getJSONObject(i)
                val rawTitle = o.optString("title", "")
                val delAt = if (o.isNull("deleted_at")) null else o.optLong("deleted_at")
                val entry = if (rawTitle.startsWith("GDE1:")) {
                    val plainJson = E2eeCrypto.decryptText(rawTitle, encKey)
                        ?: return SyncResult(false, "Decryption failed (check your E2EE passphrase).")
                    val inner = JSONObject(plainJson)
                    val tArr = inner.optJSONArray("tags") ?: JSONArray()
                    val tags = (0 until tArr.length()).map { tArr.getString(it) }
                    DiaryEntry(
                        id = 0,
                        uuid = o.getString("uuid"),
                        title = inner.optString("title", ""),
                        body = inner.optString("body", ""),
                        mood = inner.optString("mood", ""),
                        tags = tags,
                        createdAt = o.optLong("created_at", 0L),
                        updatedAt = o.optLong("updated_at", 0L),
                        deletedAt = delAt
                    )
                } else {
                    val tagsArr = o.optJSONArray("tags") ?: JSONArray()
                    val tags = (0 until tagsArr.length()).map { tagsArr.getString(it) }
                    DiaryEntry(
                        id = 0,
                        uuid = o.getString("uuid"),
                        title = rawTitle,
                        body = o.optString("body", ""),
                        mood = o.optString("mood", ""),
                        tags = tags,
                        createdAt = o.optLong("created_at", 0L),
                        updatedAt = o.optLong("updated_at", 0L),
                        deletedAt = delAt
                    )
                }
                db.upsertEntryFromSync(entry)
            }

            var downloadedMedia = 0
            val attsArr = pullJson.optJSONArray("attachments") ?: JSONArray()
            for (i in 0 until attsArr.length()) {
                val o = attsArr.getJSONObject(i)
                val delAt = if (o.isNull("deleted_at")) null else o.optLong("deleted_at")
                val att = DiaryAttachment(
                    id = 0,
                    uuid = o.getString("uuid"),
                    entryId = 0,
                    entryUuid = o.getString("entry_uuid"),
                    kind = o.optString("kind", "file"),
                    mimeType = o.optString("mime_type", "application/octet-stream"),
                    originalName = o.optString("original_name", "file"),
                    sha256 = o.getString("sha256"),
                    storageRel = o.optString("storage_rel", ""),
                    sizeBytes = o.optLong("size_bytes", 0L),
                    cloudKey = o.optString("cloud_key", ""),
                    createdAt = o.optLong("created_at", 0L),
                    deletedAt = delAt
                )
                db.upsertAttachmentFromSync(att)

                if (delAt == null && att.sha256.length == 64 && att.storageRel.isNotEmpty()) {
                    val dst = db.resolveMediaFile(att.storageRel)
                    if (!dst.exists()) {
                        dst.parentFile?.mkdirs()
                        val dcode = httpDownloadFile("$baseUrl/api/v1/media/${att.sha256}", token, dst)
                        if (dcode == 200) {
                            if (E2eeCrypto.isEncryptedFile(dst)) {
                                val plain = if (useE2ee) E2eeCrypto.decryptBytes(dst.readBytes(), encKey) else null
                                if (plain == null) {
                                    dst.delete()
                                    return SyncResult(false, "Media decryption failed (wrong E2EE passphrase).")
                                }
                                dst.writeBytes(plain)
                            }
                            downloadedMedia++
                        }
                    }
                }
            }

            if (serverTime > 0) db.setLastSyncAt(serverTime)

            SyncResult(
                ok = true,
                message = "Synced: pushed $pushedEntries / $uploadedMedia media; pulled ${entriesArr.length()} / $downloadedMedia media",
                pushedEntries = pushedEntries,
                uploadedMedia = uploadedMedia,
                pulledEntries = entriesArr.length(),
                downloadedMedia = downloadedMedia
            )
        } catch (e: Exception) {
            SyncResult(false, "Sync error: ${e.message ?: e.javaClass.simpleName}")
        }
    }

    private fun openConn(urlStr: String, method: String, token: String): HttpURLConnection {
        val conn = URL(urlStr).openConnection() as HttpURLConnection
        conn.requestMethod = method
        conn.connectTimeout = 10_000
        conn.readTimeout = 30_000
        if (token.isNotEmpty()) {
            conn.setRequestProperty("Authorization", "Bearer $token")
        }
        return conn
    }

    private fun httpHead(urlStr: String, token: String): Int {
        val conn = openConn(urlStr, "HEAD", token)
        return try {
            conn.responseCode
        } finally {
            conn.disconnect()
        }
    }

    private fun httpGet(urlStr: String, token: String): Pair<Int, String> {
        val conn = openConn(urlStr, "GET", token)
        return try {
            val code = conn.responseCode
            val stream = if (code in 200..299) conn.inputStream else conn.errorStream
            val body = stream?.bufferedReader()?.use { it.readText() } ?: ""
            code to body
        } finally {
            conn.disconnect()
        }
    }

    private fun httpPostJson(urlStr: String, token: String, json: String): Pair<Int, String> {
        val conn = openConn(urlStr, "POST", token)
        conn.doOutput = true
        conn.setRequestProperty("Content-Type", "application/json; charset=utf-8")
        return try {
            conn.outputStream.use { it.write(json.toByteArray(Charsets.UTF_8)) }
            val code = conn.responseCode
            val stream = if (code in 200..299) conn.inputStream else conn.errorStream
            val body = stream?.bufferedReader()?.use { it.readText() } ?: ""
            code to body
        } finally {
            conn.disconnect()
        }
    }

    private fun httpPutBytes(urlStr: String, token: String, bytes: ByteArray): Int {
        val conn = openConn(urlStr, "PUT", token)
        conn.doOutput = true
        conn.setRequestProperty("Content-Type", "application/octet-stream")
        conn.setFixedLengthStreamingMode(bytes.size)
        return try {
            conn.outputStream.use { it.write(bytes) }
            conn.responseCode
        } finally {
            conn.disconnect()
        }
    }

    private fun httpPutFile(urlStr: String, token: String, file: File): Int {
        val conn = openConn(urlStr, "PUT", token)
        conn.doOutput = true
        conn.setRequestProperty("Content-Type", "application/octet-stream")
        conn.setFixedLengthStreamingMode(file.length())
        return try {
            file.inputStream().use { input ->
                conn.outputStream.use { output -> input.copyTo(output) }
            }
            conn.responseCode
        } finally {
            conn.disconnect()
        }
    }

    private fun httpDownloadFile(urlStr: String, token: String, dst: File): Int {
        val conn = openConn(urlStr, "GET", token)
        return try {
            val code = conn.responseCode
            if (code == 200) {
                val tmp = File(dst.parentFile, ".dl_${System.nanoTime()}")
                conn.inputStream.use { input ->
                    FileOutputStream(tmp).use { output -> input.copyTo(output) }
                }
                tmp.renameTo(dst)
            }
            code
        } finally {
            conn.disconnect()
        }
    }
}
