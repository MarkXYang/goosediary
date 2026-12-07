package io.github.markxyang.goosediary.data

data class DiaryAttachment(
    val id: Long,
    val uuid: String,
    val entryId: Long,
    val entryUuid: String,
    val kind: String,        // "image" | "video" | "file"
    val mimeType: String,
    val originalName: String,
    val sha256: String,
    val storageRel: String,  // "media/<sha256>.<ext>"
    val sizeBytes: Long,
    val cloudKey: String,
    val createdAt: Long,
    val deletedAt: Long? = null
)

data class DiaryEntry(
    val id: Long,
    val uuid: String,
    val title: String,
    val body: String,
    val mood: String,
    val tags: List<String>,
    val createdAt: Long,
    val updatedAt: Long,
    val deletedAt: Long? = null,
    val attachments: List<DiaryAttachment> = emptyList(),
    val attachmentCount: Int = 0
)

data class SyncConfig(
    val remoteUrl: String,
    val authToken: String,
    val encKey: String,
    val lastSyncAt: Long
)

data class SyncResult(
    val ok: Boolean,
    val message: String,
    val pushedEntries: Int = 0,
    val uploadedMedia: Int = 0,
    val pulledEntries: Int = 0,
    val downloadedMedia: Int = 0
)
