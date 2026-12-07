package io.github.markxyang.goosediary.ui

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.widget.MediaController
import android.widget.VideoView
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.ArrowBack
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Delete
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import io.github.markxyang.goosediary.data.DiaryAttachment
import io.github.markxyang.goosediary.data.DiaryEntry
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

private fun formatEpoch(sec: Long): String {
    if (sec <= 0L) return ""
    val fmt = SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.getDefault())
    return fmt.format(Date(sec * 1000L))
}

private fun formatBytes(bytes: Long): String = when {
    bytes < 1024 -> "$bytes B"
    bytes < 1024 * 1024 -> String.format(Locale.US, "%.1f KB", bytes / 1024.0)
    else -> String.format(Locale.US, "%.1f MB", bytes / (1024.0 * 1024.0))
}

private fun decodeSampledBitmap(file: File, reqWidth: Int, reqHeight: Int): Bitmap? {
    if (!file.exists()) return null
    val opts = BitmapFactory.Options().apply { inJustDecodeBounds = true }
    BitmapFactory.decodeFile(file.absolutePath, opts)
    var sample = 1
    while ((opts.outWidth / sample) > reqWidth * 2 || (opts.outHeight / sample) > reqHeight * 2) {
        sample *= 2
    }
    val decodeOpts = BitmapFactory.Options().apply { inSampleSize = sample }
    return BitmapFactory.decodeFile(file.absolutePath, decodeOpts)
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun GooseDiaryApp(vm: DiaryViewModel) {
    val entries by vm.entries.collectAsState()
    val query by vm.searchQuery.collectAsState()
    val activeEntry by vm.activeEntry.collectAsState()
    val syncConfig by vm.syncConfig.collectAsState()
    val themeMode by vm.themeMode.collectAsState()
    val isSyncing by vm.isSyncing.collectAsState()
    val statusMsg by vm.statusMessage.collectAsState()

    val snackbarHostState = remember { SnackbarHostState() }
    var showSyncSettings by remember { mutableStateOf(false) }

    LaunchedEffect(statusMsg) {
        if (statusMsg != null) {
            snackbarHostState.showSnackbar(statusMsg!!)
            vm.clearStatus()
        }
    }

    if (showSyncSettings) {
        SyncSettingsDialog(
            initialUrl = syncConfig.remoteUrl,
            initialToken = syncConfig.authToken,
            lastSyncAt = syncConfig.lastSyncAt,
            themeMode = themeMode,
            onThemeChange = vm::setThemeMode,
            onDismiss = { showSyncSettings = false },
            onSave = { url, tok ->
                vm.saveSyncConfig(url, tok)
                showSyncSettings = false
            },
            onFullSync = {
                showSyncSettings = false
                vm.syncNow(fullSync = true)
            }
        )
    }

    val entry = activeEntry
    if (entry != null) {
        EntryEditorScreen(
            entry = entry,
            snackbarHostState = snackbarHostState,
            resolveMediaFile = vm::resolveMediaFile,
            onBack = { vm.closeEntry() },
            onSave = { t, b, m, tags -> vm.saveEntry(entry.id, t, b, m, tags) },
            onDelete = { vm.deleteEntry(entry.id) },
            onAttachUri = { uri -> vm.attachMedia(entry.id, uri) },
            onRemoveAttachment = { attId -> vm.removeAttachment(entry.id, attId) }
        )
    } else {
        TimelineScreen(
            entries = entries,
            query = query,
            isSyncing = isSyncing,
            snackbarHostState = snackbarHostState,
            onQueryChange = vm::setSearchQuery,
            onSelectEntry = vm::openEntry,
            onNewEntry = vm::createNewEntry,
            onSync = { vm.syncNow(false) },
            onOpenSettings = { showSyncSettings = true }
        )
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun TimelineScreen(
    entries: List<DiaryEntry>,
    query: String,
    isSyncing: Boolean,
    snackbarHostState: SnackbarHostState,
    onQueryChange: (String) -> Unit,
    onSelectEntry: (Long) -> Unit,
    onNewEntry: () -> Unit,
    onSync: () -> Unit,
    onOpenSettings: () -> Unit
) {
    Scaffold(
        snackbarHost = { SnackbarHost(snackbarHostState) },
        topBar = {
            TopAppBar(
                title = { Text("GooseDiary", fontWeight = FontWeight.SemiBold) },
                actions = {
                    if (isSyncing) {
                        CircularProgressIndicator(
                            modifier = Modifier.size(22.dp).padding(end = 8.dp),
                            strokeWidth = 2.dp
                        )
                    } else {
                        IconButton(onClick = onSync) {
                            Icon(Icons.Default.Refresh, contentDescription = "Sync")
                        }
                    }
                    IconButton(onClick = onOpenSettings) {
                        Icon(Icons.Default.Settings, contentDescription = "Sync Settings")
                    }
                }
            )
        },
        floatingActionButton = {
            FloatingActionButton(onClick = onNewEntry) {
                Icon(Icons.Default.Add, contentDescription = "New Entry")
            }
        }
    ) { padding ->
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(padding)
                .padding(horizontal = 12.dp)
        ) {
            OutlinedTextField(
                value = query,
                onValueChange = onQueryChange,
                modifier = Modifier.fillMaxWidth().padding(vertical = 8.dp),
                placeholder = { Text("Search diary…") },
                leadingIcon = { Icon(Icons.Default.Search, contentDescription = null) },
                singleLine = true
            )

            if (entries.isEmpty()) {
                Box(modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                    Text(
                        text = if (query.isBlank()) "No entries yet. Tap + to write your first diary entry!"
                        else "No matching entries.",
                        style = MaterialTheme.typography.bodyLarge,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            } else {
                LazyColumn(
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                    contentPadding = PaddingValues(bottom = 84.dp)
                ) {
                    items(entries, key = { it.id }) { e ->
                        Card(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clickable { onSelectEntry(e.id) }
                        ) {
                            Column(modifier = Modifier.padding(14.dp)) {
                                Text(
                                    text = e.title.ifBlank { "(untitled)" },
                                    style = MaterialTheme.typography.titleMedium,
                                    fontWeight = FontWeight.SemiBold,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis
                                )
                                Spacer(Modifier.height(4.dp))
                                val meta = buildString {
                                    append(formatEpoch(e.createdAt))
                                    if (e.mood.isNotBlank()) append("  •  ${e.mood}")
                                    if (e.attachmentCount > 0) append("  •  📎 ${e.attachmentCount}")
                                }
                                Text(
                                    text = meta,
                                    style = MaterialTheme.typography.labelMedium,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant
                                )
                                if (e.body.isNotBlank()) {
                                    Spacer(Modifier.height(4.dp))
                                    Text(
                                        text = e.body,
                                        style = MaterialTheme.typography.bodyMedium,
                                        maxLines = 2,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                }
                                if (e.tags.isNotEmpty()) {
                                    Spacer(Modifier.height(6.dp))
                                    Text(
                                        text = e.tags.joinToString("  ") { "#$it" },
                                        style = MaterialTheme.typography.labelSmall,
                                        color = MaterialTheme.colorScheme.primary
                                    )
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun EntryEditorScreen(
    entry: DiaryEntry,
    snackbarHostState: SnackbarHostState,
    resolveMediaFile: (String) -> File,
    onBack: () -> Unit,
    onSave: (title: String, body: String, mood: String, tagsCsv: String) -> Unit,
    onDelete: () -> Unit,
    onAttachUri: (Uri) -> Unit,
    onRemoveAttachment: (Long) -> Unit
) {
    var title by remember(entry.id) { mutableStateOf(entry.title) }
    var mood by remember(entry.id) { mutableStateOf(entry.mood) }
    var tagsCsv by remember(entry.id) { mutableStateOf(entry.tags.joinToString(", ")) }
    var body by remember(entry.id) { mutableStateOf(entry.body) }

    var previewAttachment by remember { mutableStateOf<DiaryAttachment?>(null) }

    val mediaPicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.PickVisualMedia()
    ) { uri ->
        if (uri != null) onAttachUri(uri)
    }

    if (previewAttachment != null) {
        MediaViewerDialog(
            att = previewAttachment!!,
            file = resolveMediaFile(previewAttachment!!.storageRel),
            onDismiss = { previewAttachment = null }
        )
    }

    Scaffold(
        snackbarHost = { SnackbarHost(snackbarHostState) },
        topBar = {
            TopAppBar(
                title = { Text("Entry #${entry.id}") },
                navigationIcon = {
                    IconButton(onClick = onBack) {
                        Icon(Icons.Default.ArrowBack, contentDescription = "Back")
                    }
                },
                actions = {
                    TextButton(onClick = { onSave(title, body, mood, tagsCsv) }) {
                        Text("Save", fontWeight = FontWeight.Bold)
                    }
                    IconButton(onClick = onDelete) {
                        Icon(Icons.Default.Delete, contentDescription = "Delete")
                    }
                }
            )
        }
    ) { padding ->
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(padding)
                .verticalScroll(rememberScrollState())
                .padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Text(
                text = "Created: ${formatEpoch(entry.createdAt)}  •  Updated: ${formatEpoch(entry.updatedAt)}",
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )

            OutlinedTextField(
                value = title,
                onValueChange = { title = it },
                label = { Text("Title") },
                modifier = Modifier.fillMaxWidth(),
                singleLine = true
            )

            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                OutlinedTextField(
                    value = mood,
                    onValueChange = { mood = it },
                    label = { Text("Mood") },
                    modifier = Modifier.weight(1f),
                    singleLine = true
                )
                OutlinedTextField(
                    value = tagsCsv,
                    onValueChange = { tagsCsv = it },
                    label = { Text("Tags (comma)") },
                    modifier = Modifier.weight(1.6f),
                    singleLine = true
                )
            }

            OutlinedTextField(
                value = body,
                onValueChange = { body = it },
                label = { Text("Diary entry") },
                modifier = Modifier.fillMaxWidth().heightIn(min = 200.dp)
            )

            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
                modifier = Modifier.fillMaxWidth()
            ) {
                Text(
                    text = "Pictures & Videos (${entry.attachments.size})",
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.SemiBold
                )
                OutlinedButton(onClick = {
                    mediaPicker.launch(
                        PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageAndVideo)
                    )
                }) {
                    Icon(Icons.Default.Add, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(4.dp))
                    Text("Attach Photo / Video")
                }
            }

            if (entry.attachments.isNotEmpty()) {
                LazyRow(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    items(entry.attachments, key = { it.id }) { att ->
                        AttachmentCard(
                            att = att,
                            file = resolveMediaFile(att.storageRel),
                            onOpen = { previewAttachment = att },
                            onRemove = { onRemoveAttachment(att.id) }
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun AttachmentCard(
    att: DiaryAttachment,
    file: File,
    onOpen: () -> Unit,
    onRemove: () -> Unit
) {
    val bmp = remember(att.sha256, file.exists()) {
        if (att.kind == "image") decodeSampledBitmap(file, 240, 180) else null
    }
    Card(
        modifier = Modifier
            .width(150.dp)
            .clickable(onClick = onOpen)
    ) {
        Column(modifier = Modifier.padding(6.dp)) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(96.dp)
                    .clip(RoundedCornerShape(6.dp))
                    .background(MaterialTheme.colorScheme.surfaceVariant),
                contentAlignment = Alignment.Center
            ) {
                if (bmp != null) {
                    Image(
                        bitmap = bmp.asImageBitmap(),
                        contentDescription = att.originalName,
                        contentScale = ContentScale.Crop,
                        modifier = Modifier.fillMaxSize()
                    )
                } else {
                    Column(horizontalAlignment = Alignment.CenterHorizontally) {
                        Icon(
                            Icons.Default.PlayArrow,
                            contentDescription = att.kind,
                            modifier = Modifier.size(36.dp)
                        )
                        Text(att.kind.uppercase(), style = MaterialTheme.typography.labelSmall)
                    }
                }
                IconButton(
                    onClick = onRemove,
                    modifier = Modifier
                        .align(Alignment.TopEnd)
                        .size(26.dp)
                        .background(Color.Black.copy(alpha = 0.55f), RoundedCornerShape(13.dp))
                ) {
                    Icon(
                        Icons.Default.Close,
                        contentDescription = "Remove",
                        tint = Color.White,
                        modifier = Modifier.size(16.dp)
                    )
                }
            }
            Spacer(Modifier.height(4.dp))
            Text(
                text = att.originalName,
                style = MaterialTheme.typography.labelMedium,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
            Text(
                text = formatBytes(att.sizeBytes),
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
    }
}

@Composable
private fun MediaViewerDialog(
    att: DiaryAttachment,
    file: File,
    onDismiss: () -> Unit
) {
    Dialog(
        onDismissRequest = onDismiss,
        properties = DialogProperties(usePlatformDefaultWidth = false)
    ) {
        Surface(
            modifier = Modifier.fillMaxSize(),
            color = Color.Black
        ) {
            Box(modifier = Modifier.fillMaxSize()) {
                if (!file.exists()) {
                    Text(
                        text = "Media file not found locally. Try Sync to download.",
                        color = Color.White,
                        modifier = Modifier.align(Alignment.Center).padding(24.dp)
                    )
                } else if (att.kind == "image") {
                    val bmp = remember(file.absolutePath) { decodeSampledBitmap(file, 1440, 1440) }
                    if (bmp != null) {
                        Image(
                            bitmap = bmp.asImageBitmap(),
                            contentDescription = att.originalName,
                            contentScale = ContentScale.Fit,
                            modifier = Modifier.fillMaxSize()
                        )
                    }
                } else if (att.kind == "video") {
                    AndroidView(
                        factory = { ctx ->
                            VideoView(ctx).apply {
                                val ctrl = MediaController(ctx)
                                ctrl.setAnchorView(this)
                                setMediaController(ctrl)
                                setVideoURI(Uri.fromFile(file))
                                setOnPreparedListener { mp ->
                                    mp.isLooping = false
                                    start()
                                }
                            }
                        },
                        modifier = Modifier.fillMaxSize().align(Alignment.Center)
                    )
                } else {
                    Text(
                        text = "${att.originalName} (${formatBytes(att.sizeBytes)})",
                        color = Color.White,
                        modifier = Modifier.align(Alignment.Center)
                    )
                }

                IconButton(
                    onClick = onDismiss,
                    modifier = Modifier
                        .align(Alignment.TopEnd)
                        .padding(16.dp)
                        .background(Color.Black.copy(alpha = 0.6f), RoundedCornerShape(20.dp))
                ) {
                    Icon(Icons.Default.Close, contentDescription = "Close", tint = Color.White)
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun SyncSettingsDialog(
    initialUrl: String,
    initialToken: String,
    lastSyncAt: Long,
    themeMode: ThemeMode,
    onThemeChange: (ThemeMode) -> Unit,
    onDismiss: () -> Unit,
    onSave: (String, String) -> Unit,
    onFullSync: () -> Unit
) {
    var url by remember { mutableStateOf(initialUrl) }
    var token by remember { mutableStateOf(initialToken) }

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("Settings") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text(
                    text = "Appearance",
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.SemiBold
                )
                Row(
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    ThemeMode.entries.forEach { mode ->
                        FilterChip(
                            selected = themeMode == mode,
                            onClick = { onThemeChange(mode) },
                            label = { Text(mode.label) }
                        )
                    }
                }
                HorizontalDivider(modifier = Modifier.padding(vertical = 2.dp))
                Text(
                    text = "Cloud Sync",
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.SemiBold
                )
                OutlinedTextField(
                    value = url,
                    onValueChange = { url = it },
                    label = { Text("Server URL (e.g. http://10.0.0.170:8080)") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth()
                )
                OutlinedTextField(
                    value = token,
                    onValueChange = { token = it },
                    label = { Text("Auth Token") },
                    visualTransformation = PasswordVisualTransformation(),
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth()
                )
                Text(
                    text = "Last sync: ${if (lastSyncAt > 0) formatEpoch(lastSyncAt) else "never"}",
                    style = MaterialTheme.typography.labelMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        },
        confirmButton = {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                TextButton(onClick = {
                    onSave(url, token)
                    onFullSync()
                }) {
                    Text("Save & Full Sync")
                }
                Button(onClick = { onSave(url, token) }) {
                    Text("Save")
                }
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) { Text("Cancel") }
        }
    )
}
