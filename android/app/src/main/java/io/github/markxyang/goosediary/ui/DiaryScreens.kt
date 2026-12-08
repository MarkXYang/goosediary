package io.github.markxyang.goosediary.ui

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.hardware.biometrics.BiometricPrompt
import android.net.Uri
import android.os.Build
import android.os.CancellationSignal
import android.widget.MediaController
import android.widget.VideoView
import androidx.compose.ui.platform.LocalContext
import androidx.compose.material.icons.filled.Lock
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.content.FileProvider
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
    val trashEntries by vm.trashEntries.collectAsState()
    val showTrash by vm.showTrash.collectAsState()
    val query by vm.searchQuery.collectAsState()
    val activeEntry by vm.activeEntry.collectAsState()
    val syncConfig by vm.syncConfig.collectAsState()
    val themeMode by vm.themeMode.collectAsState()
    val pinEnabled by vm.pinEnabled.collectAsState()
    val biometricEnabled by vm.biometricEnabled.collectAsState()
    val isLocked by vm.isLocked.collectAsState()
    val autoSyncEnabled by vm.autoSyncEnabled.collectAsState()
    val autoSyncWifiOnly by vm.autoSyncWifiOnly.collectAsState()
    val autoSyncIntervalMin by vm.autoSyncIntervalMin.collectAsState()
    val isSyncing by vm.isSyncing.collectAsState()
    val statusMsg by vm.statusMessage.collectAsState()

    if (isLocked) {
        LockScreen(
            biometricEnabled = biometricEnabled,
            onVerifyPin = vm::verifyPin,
            onBiometricSuccess = vm::unlockWithBiometric
        )
        return
    }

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
            initialEncKey = syncConfig.encKey,
            lastSyncAt = syncConfig.lastSyncAt,
            themeMode = themeMode,
            pinEnabled = pinEnabled,
            biometricEnabled = biometricEnabled,
            autoSyncEnabled = autoSyncEnabled,
            autoSyncWifiOnly = autoSyncWifiOnly,
            autoSyncIntervalMin = autoSyncIntervalMin,
            onThemeChange = vm::setThemeMode,
            onSetPin = vm::setPin,
            onSetBiometric = vm::setBiometricEnabled,
            onUpdateAutoSync = vm::updateAutoSync,
            onDismiss = { showSyncSettings = false },
            onSave = { url, tok, key ->
                vm.saveSyncConfig(url, tok, key)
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
    } else if (showTrash) {
        TrashScreen(
            entries = trashEntries,
            snackbarHostState = snackbarHostState,
            onBack = { vm.setShowTrash(false) },
            onRestore = vm::restoreEntry,
            onDeleteForever = vm::hardDeleteEntry
        )
    } else {
        TimelineScreen(
            entries = entries,
            trashCount = trashEntries.size,
            query = query,
            isSyncing = isSyncing,
            snackbarHostState = snackbarHostState,
            onQueryChange = vm::setSearchQuery,
            onSelectEntry = vm::openEntry,
            onNewEntry = vm::createNewEntry,
            onOpenTrash = { vm.setShowTrash(true) },
            onSync = { vm.syncNow(false) },
            onOpenSettings = { showSyncSettings = true }
        )
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun TimelineScreen(
    entries: List<DiaryEntry>,
    trashCount: Int,
    query: String,
    isSyncing: Boolean,
    snackbarHostState: SnackbarHostState,
    onQueryChange: (String) -> Unit,
    onSelectEntry: (Long) -> Unit,
    onNewEntry: () -> Unit,
    onOpenTrash: () -> Unit,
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
                    IconButton(onClick = onOpenTrash) {
                        Icon(
                            Icons.Default.Delete,
                            contentDescription = "Trash ($trashCount)"
                        )
                    }
                    IconButton(onClick = onOpenSettings) {
                        Icon(Icons.Default.Settings, contentDescription = "Settings")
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
    var showDeleteConfirm by remember { mutableStateOf(false) }

    val context = LocalContext.current
    var pendingCaptureUri by remember { mutableStateOf<Uri?>(null) }
    var pendingCaptureFile by remember { mutableStateOf<File?>(null) }

    fun createCaptureUri(prefix: String, ext: String): Uri {
        val dir = File(context.cacheDir, "camera").apply { mkdirs() }
        val file = File(dir, "${prefix}_${System.currentTimeMillis()}.$ext")
        pendingCaptureFile = file
        val uri = FileProvider.getUriForFile(context, "${context.packageName}.fileprovider", file)
        pendingCaptureUri = uri
        return uri
    }

    val mediaPicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.PickVisualMedia()
    ) { uri ->
        if (uri != null) onAttachUri(uri)
    }

    val photoCapture = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.TakePicture()
    ) { ok ->
        val uri = pendingCaptureUri
        if (ok && uri != null) {
            onAttachUri(uri)
        } else {
            pendingCaptureFile?.delete()
        }
        pendingCaptureUri = null
        pendingCaptureFile = null
    }

    val videoCapture = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.CaptureVideo()
    ) { ok ->
        val uri = pendingCaptureUri
        if (ok && uri != null) {
            onAttachUri(uri)
        } else {
            pendingCaptureFile?.delete()
        }
        pendingCaptureUri = null
        pendingCaptureFile = null
    }

    if (showDeleteConfirm) {
        AlertDialog(
            onDismissRequest = { showDeleteConfirm = false },
            title = { Text("Delete entry?") },
            text = { Text("This will delete \"${title.ifBlank { "(untitled)" }}\" across synced devices.") },
            confirmButton = {
                TextButton(onClick = {
                    showDeleteConfirm = false
                    onDelete()
                }) {
                    Text("Delete", color = MaterialTheme.colorScheme.error)
                }
            },
            dismissButton = {
                TextButton(onClick = { showDeleteConfirm = false }) { Text("Cancel") }
            }
        )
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
                    IconButton(onClick = { showDeleteConfirm = true }) {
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

            Text(
                text = "Pictures & Videos (${entry.attachments.size})",
                style = MaterialTheme.typography.titleSmall,
                fontWeight = FontWeight.SemiBold
            )

            Row(
                horizontalArrangement = Arrangement.spacedBy(8.dp),
                modifier = Modifier.fillMaxWidth()
            ) {
                OutlinedButton(
                    onClick = {
                        mediaPicker.launch(
                            PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageAndVideo)
                        )
                    },
                    modifier = Modifier.weight(1f),
                    contentPadding = PaddingValues(horizontal = 8.dp, vertical = 6.dp)
                ) {
                    Text("Gallery", maxLines = 1)
                }
                OutlinedButton(
                    onClick = {
                        val uri = createCaptureUri("photo", "jpg")
                        photoCapture.launch(uri)
                    },
                    modifier = Modifier.weight(1f),
                    contentPadding = PaddingValues(horizontal = 8.dp, vertical = 6.dp)
                ) {
                    Text("Photo", maxLines = 1)
                }
                OutlinedButton(
                    onClick = {
                        val uri = createCaptureUri("video", "mp4")
                        videoCapture.launch(uri)
                    },
                    modifier = Modifier.weight(1f),
                    contentPadding = PaddingValues(horizontal = 8.dp, vertical = 6.dp)
                ) {
                    Text("Video", maxLines = 1)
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
    initialEncKey: String,
    lastSyncAt: Long,
    themeMode: ThemeMode,
    pinEnabled: Boolean,
    biometricEnabled: Boolean,
    autoSyncEnabled: Boolean,
    autoSyncWifiOnly: Boolean,
    autoSyncIntervalMin: Long,
    onThemeChange: (ThemeMode) -> Unit,
    onSetPin: (String) -> Unit,
    onSetBiometric: (Boolean) -> Unit,
    onUpdateAutoSync: (Boolean, Boolean, Long) -> Unit,
    onDismiss: () -> Unit,
    onSave: (String, String, String) -> Unit,
    onFullSync: () -> Unit
) {
    var url by remember { mutableStateOf(initialUrl) }
    var token by remember { mutableStateOf(initialToken) }
    var encKey by remember { mutableStateOf(initialEncKey) }
    var newPin by remember { mutableStateOf("") }

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("Settings") },
        text = {
            Column(
                modifier = Modifier.verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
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
                    text = "Cloud Sync & E2EE",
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
                OutlinedTextField(
                    value = encKey,
                    onValueChange = { encKey = it },
                    label = { Text("E2EE Passphrase (optional)") },
                    visualTransformation = PasswordVisualTransformation(),
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth()
                )
                Text(
                    text = "Last sync: ${if (lastSyncAt > 0) formatEpoch(lastSyncAt) else "never"}",
                    style = MaterialTheme.typography.labelMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )

                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Text("Background auto-sync")
                    Switch(
                        checked = autoSyncEnabled,
                        onCheckedChange = { onUpdateAutoSync(it, autoSyncWifiOnly, autoSyncIntervalMin) }
                    )
                }
                if (autoSyncEnabled) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Text("Wi-Fi only")
                        Switch(
                            checked = autoSyncWifiOnly,
                            onCheckedChange = { onUpdateAutoSync(true, it, autoSyncIntervalMin) }
                        )
                    }
                    Row(
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        listOf(15L to "15m", 60L to "1h", 360L to "6h").forEach { (mins, lbl) ->
                            FilterChip(
                                selected = autoSyncIntervalMin == mins,
                                onClick = { onUpdateAutoSync(true, autoSyncWifiOnly, mins) },
                                label = { Text(lbl) }
                            )
                        }
                    }
                }

                HorizontalDivider(modifier = Modifier.padding(vertical = 2.dp))
                Text(
                    text = "App Lock (PIN / Biometric)",
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.SemiBold
                )
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    OutlinedTextField(
                        value = newPin,
                        onValueChange = { if (it.length <= 6 && it.all { ch -> ch.isDigit() }) newPin = it },
                        label = { Text(if (pinEnabled) "New PIN (4-6 digits)" else "Set PIN (4-6 digits)") },
                        visualTransformation = PasswordVisualTransformation(),
                        singleLine = true,
                        modifier = Modifier.weight(1f)
                    )
                    Button(
                        onClick = {
                            if (newPin.length >= 4) {
                                onSetPin(newPin)
                                newPin = ""
                            }
                        },
                        enabled = newPin.length >= 4
                    ) {
                        Text("Set")
                    }
                }
                if (pinEnabled) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Text("Biometric unlock (API 28+)")
                        Switch(checked = biometricEnabled, onCheckedChange = onSetBiometric)
                    }
                    TextButton(onClick = { onSetPin("") }) {
                        Text("Disable PIN Lock", color = MaterialTheme.colorScheme.error)
                    }
                }
            }
        },
        confirmButton = {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                TextButton(onClick = {
                    onSave(url, token, encKey)
                    onFullSync()
                }) {
                    Text("Save & Full Sync")
                }
                Button(onClick = { onSave(url, token, encKey) }) {
                    Text("Save")
                }
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) { Text("Cancel") }
        }
    )
}

@Composable
private fun LockScreen(
    biometricEnabled: Boolean,
    onVerifyPin: (String) -> Boolean,
    onBiometricSuccess: () -> Unit
) {
    val context = LocalContext.current
    var pin by remember { mutableStateOf("") }
    var errorMsg by remember { mutableStateOf<String?>(null) }

    fun triggerBiometric() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            try {
                val prompt = BiometricPrompt.Builder(context)
                    .setTitle("Unlock GooseDiary")
                    .setSubtitle("Authenticate to access your private diary")
                    .setNegativeButton("Use PIN", context.mainExecutor) { _, _ -> }
                    .build()
                prompt.authenticate(
                    CancellationSignal(),
                    context.mainExecutor,
                    object : BiometricPrompt.AuthenticationCallback() {
                        override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult?) {
                            onBiometricSuccess()
                        }
                    }
                )
            } catch (_: Exception) {
                errorMsg = "Biometric prompt unavailable; use PIN."
            }
        }
    }

    LaunchedEffect(biometricEnabled) {
        if (biometricEnabled) triggerBiometric()
    }

    Surface(modifier = Modifier.fillMaxSize()) {
        Column(
            modifier = Modifier.fillMaxSize().padding(32.dp),
            verticalArrangement = Arrangement.Center,
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            Icon(
                Icons.Default.Lock,
                contentDescription = "Locked",
                modifier = Modifier.size(56.dp),
                tint = MaterialTheme.colorScheme.primary
            )
            Spacer(Modifier.height(12.dp))
            Text("GooseDiary Locked", style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.SemiBold)
            Spacer(Modifier.height(16.dp))
            OutlinedTextField(
                value = pin,
                onValueChange = {
                    if (it.length <= 6 && it.all { ch -> ch.isDigit() }) {
                        pin = it
                        errorMsg = null
                    }
                },
                label = { Text("Enter PIN") },
                visualTransformation = PasswordVisualTransformation(),
                singleLine = true,
                modifier = Modifier.width(220.dp)
            )
            if (errorMsg != null) {
                Spacer(Modifier.height(8.dp))
                Text(errorMsg!!, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
            }
            Spacer(Modifier.height(16.dp))
            Button(
                onClick = {
                    if (!onVerifyPin(pin)) {
                        errorMsg = "Incorrect PIN"
                        pin = ""
                    }
                },
                modifier = Modifier.width(220.dp)
            ) {
                Text("Unlock")
            }
            if (biometricEnabled && Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                Spacer(Modifier.height(10.dp))
                OutlinedButton(
                    onClick = { triggerBiometric() },
                    modifier = Modifier.width(220.dp)
                ) {
                    Text("Use Fingerprint / Face")
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun TrashScreen(
    entries: List<DiaryEntry>,
    snackbarHostState: SnackbarHostState,
    onBack: () -> Unit,
    onRestore: (Long) -> Unit,
    onDeleteForever: (Long) -> Unit
) {
    Scaffold(
        snackbarHost = { SnackbarHost(snackbarHostState) },
        topBar = {
            TopAppBar(
                title = { Text("Trash (${entries.size})", fontWeight = FontWeight.SemiBold) },
                navigationIcon = {
                    IconButton(onClick = onBack) {
                        Icon(Icons.Default.ArrowBack, contentDescription = "Back")
                    }
                }
            )
        }
    ) { padding ->
        if (entries.isEmpty()) {
            Box(
                modifier = Modifier.fillMaxSize().padding(padding),
                contentAlignment = Alignment.Center
            ) {
                Text(
                    text = "Trash is empty.",
                    style = MaterialTheme.typography.bodyLarge,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        } else {
            LazyColumn(
                modifier = Modifier.fillMaxSize().padding(padding).padding(horizontal = 12.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
                contentPadding = PaddingValues(vertical = 8.dp)
            ) {
                items(entries, key = { it.id }) { e ->
                    Card(modifier = Modifier.fillMaxWidth()) {
                        Column(modifier = Modifier.padding(14.dp)) {
                            Text(
                                text = e.title.ifBlank { "(untitled)" },
                                style = MaterialTheme.typography.titleMedium,
                                fontWeight = FontWeight.SemiBold
                            )
                            Text(
                                text = "Deleted: ${formatEpoch(e.deletedAt ?: e.updatedAt)}",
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
                            Spacer(Modifier.height(8.dp))
                            Row(
                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                                modifier = Modifier.fillMaxWidth()
                            ) {
                                Button(onClick = { onRestore(e.id) }) {
                                    Text("Restore")
                                }
                                TextButton(onClick = { onDeleteForever(e.id) }) {
                                    Text("Delete Forever", color = MaterialTheme.colorScheme.error)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
