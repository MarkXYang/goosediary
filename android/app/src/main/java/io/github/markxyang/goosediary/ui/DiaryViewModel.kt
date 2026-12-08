package io.github.markxyang.goosediary.ui

import android.app.Application
import android.net.Uri
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import io.github.markxyang.goosediary.data.DiaryDatabase
import io.github.markxyang.goosediary.data.DiaryEntry
import io.github.markxyang.goosediary.data.SyncClient
import io.github.markxyang.goosediary.data.SyncConfig
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

class DiaryViewModel(app: Application) : AndroidViewModel(app) {

    private val db = DiaryDatabase(app.applicationContext)
    private val syncClient = SyncClient(db)
    private val prefs = app.getSharedPreferences("goosediary_prefs", android.content.Context.MODE_PRIVATE)

    private val _themeMode = MutableStateFlow(ThemeMode.fromKey(prefs.getString("theme_mode", "system")))
    val themeMode: StateFlow<ThemeMode> = _themeMode.asStateFlow()

    private val _pinEnabled = MutableStateFlow(prefs.getString("pin_hash", "").orEmpty().isNotEmpty())
    val pinEnabled: StateFlow<Boolean> = _pinEnabled.asStateFlow()

    private val _biometricEnabled = MutableStateFlow(prefs.getBoolean("bio_enabled", false))
    val biometricEnabled: StateFlow<Boolean> = _biometricEnabled.asStateFlow()

    private val _isLocked = MutableStateFlow(prefs.getString("pin_hash", "").orEmpty().isNotEmpty())
    val isLocked: StateFlow<Boolean> = _isLocked.asStateFlow()

    private val _autoSyncEnabled = MutableStateFlow(prefs.getBoolean("auto_sync_enabled", false))
    val autoSyncEnabled: StateFlow<Boolean> = _autoSyncEnabled.asStateFlow()

    private val _autoSyncWifiOnly = MutableStateFlow(prefs.getBoolean("auto_sync_wifi_only", true))
    val autoSyncWifiOnly: StateFlow<Boolean> = _autoSyncWifiOnly.asStateFlow()

    private val _autoSyncIntervalMin = MutableStateFlow(prefs.getLong("auto_sync_interval_min", 60L))
    val autoSyncIntervalMin: StateFlow<Long> = _autoSyncIntervalMin.asStateFlow()

    private val _entries = MutableStateFlow<List<DiaryEntry>>(emptyList())
    val entries: StateFlow<List<DiaryEntry>> = _entries.asStateFlow()

    private val _trashEntries = MutableStateFlow<List<DiaryEntry>>(emptyList())
    val trashEntries: StateFlow<List<DiaryEntry>> = _trashEntries.asStateFlow()

    private val _showTrash = MutableStateFlow(false)
    val showTrash: StateFlow<Boolean> = _showTrash.asStateFlow()

    private val _searchQuery = MutableStateFlow("")
    val searchQuery: StateFlow<String> = _searchQuery.asStateFlow()

    private val _activeEntry = MutableStateFlow<DiaryEntry?>(null)
    val activeEntry: StateFlow<DiaryEntry?> = _activeEntry.asStateFlow()

    private val _syncConfig = MutableStateFlow(db.getSyncConfig())
    val syncConfig: StateFlow<SyncConfig> = _syncConfig.asStateFlow()

    private val _isSyncing = MutableStateFlow(false)
    val isSyncing: StateFlow<Boolean> = _isSyncing.asStateFlow()

    private val _statusMessage = MutableStateFlow<String?>(null)
    val statusMessage: StateFlow<String?> = _statusMessage.asStateFlow()

    init {
        refreshList()
    }

    fun setThemeMode(mode: ThemeMode) {
        prefs.edit().putString("theme_mode", mode.key).apply()
        _themeMode.value = mode
    }

    fun setPin(pin: String) {
        if (pin.isEmpty()) {
            prefs.edit().remove("pin_hash").putBoolean("bio_enabled", false).apply()
            _pinEnabled.value = false
            _biometricEnabled.value = false
            _isLocked.value = false
            _statusMessage.value = "App lock disabled."
        } else {
            val hash = io.github.markxyang.goosediary.data.E2eeCrypto.hashPin(pin)
            prefs.edit().putString("pin_hash", hash).apply()
            _pinEnabled.value = true
            _statusMessage.value = "PIN lock enabled."
        }
    }

    fun setBiometricEnabled(enabled: Boolean) {
        prefs.edit().putBoolean("bio_enabled", enabled).apply()
        _biometricEnabled.value = enabled
    }

    fun verifyPin(pin: String): Boolean {
        val stored = prefs.getString("pin_hash", "").orEmpty()
        if (stored.isEmpty()) {
            _isLocked.value = false
            return true
        }
        val ok = io.github.markxyang.goosediary.data.E2eeCrypto.hashPin(pin) == stored
        if (ok) _isLocked.value = false
        return ok
    }

    fun unlockWithBiometric() {
        _isLocked.value = false
    }

    fun lockIfEnabled() {
        if (_pinEnabled.value) _isLocked.value = true
    }

    fun updateAutoSync(enabled: Boolean, wifiOnly: Boolean, intervalMin: Long) {
        prefs.edit()
            .putBoolean("auto_sync_enabled", enabled)
            .putBoolean("auto_sync_wifi_only", wifiOnly)
            .putLong("auto_sync_interval_min", intervalMin)
            .apply()
        _autoSyncEnabled.value = enabled
        _autoSyncWifiOnly.value = wifiOnly
        _autoSyncIntervalMin.value = intervalMin
        io.github.markxyang.goosediary.data.AutoSyncScheduler.apply(
            getApplication(), enabled, wifiOnly, intervalMin
        )
        _statusMessage.value = if (enabled) {
            "Auto-sync enabled (every ${intervalMin}m${if (wifiOnly) ", Wi-Fi only" else ""})."
        } else {
            "Auto-sync disabled."
        }
    }

    fun clearStatus() {
        _statusMessage.value = null
    }

    fun resolveMediaFile(storageRel: String): File = db.resolveMediaFile(storageRel)

    fun setSearchQuery(q: String) {
        _searchQuery.value = q
        refreshList()
    }

    fun refreshList() {
        val q = _searchQuery.value
        viewModelScope.launch(Dispatchers.IO) {
            _entries.value = db.listEntries(q)
            _trashEntries.value = db.listTrashEntries()
        }
    }

    fun setShowTrash(show: Boolean) {
        _showTrash.value = show
        refreshList()
    }

    fun restoreEntry(id: Long) {
        viewModelScope.launch(Dispatchers.IO) {
            if (db.restoreEntry(id)) {
                _entries.value = db.listEntries(_searchQuery.value)
                _trashEntries.value = db.listTrashEntries()
                _statusMessage.value = "Entry restored."
            }
        }
    }

    fun hardDeleteEntry(id: Long) {
        viewModelScope.launch(Dispatchers.IO) {
            if (db.hardDeleteEntry(id)) {
                _trashEntries.value = db.listTrashEntries()
                _statusMessage.value = "Entry permanently deleted."
            }
        }
    }

    fun openEntry(id: Long) {
        viewModelScope.launch(Dispatchers.IO) {
            _activeEntry.value = db.getEntry(id)
        }
    }

    fun closeEntry() {
        _activeEntry.value = null
        refreshList()
    }

    fun createNewEntry() {
        viewModelScope.launch(Dispatchers.IO) {
            val id = db.createEntry("New Entry", "", "", "")
            if (id > 0) {
                _activeEntry.value = db.getEntry(id)
                _entries.value = db.listEntries(_searchQuery.value)
            }
        }
    }

    fun saveEntry(id: Long, title: String, body: String, mood: String, tagsCsv: String) {
        viewModelScope.launch(Dispatchers.IO) {
            if (db.updateEntry(id, title, body, mood, tagsCsv)) {
                _activeEntry.value = db.getEntry(id)
                _entries.value = db.listEntries(_searchQuery.value)
                _statusMessage.value = "Saved."
            }
        }
    }

    fun deleteEntry(id: Long) {
        viewModelScope.launch(Dispatchers.IO) {
            if (db.softDeleteEntry(id)) {
                _activeEntry.value = null
                _entries.value = db.listEntries(_searchQuery.value)
                _trashEntries.value = db.listTrashEntries()
                _statusMessage.value = "Moved to Trash (can be restored)."
            }
        }
    }

    fun attachMedia(entryId: Long, uri: Uri) {
        viewModelScope.launch(Dispatchers.IO) {
            val att = db.attachFromUri(entryId, uri)
            if (att != null) {
                _activeEntry.value = db.getEntry(entryId)
                _entries.value = db.listEntries(_searchQuery.value)
                _statusMessage.value = "Attached ${att.originalName} (${att.kind})"
            } else {
                _statusMessage.value = "Failed to attach media."
            }
        }
    }

    fun removeAttachment(entryId: Long, attId: Long) {
        viewModelScope.launch(Dispatchers.IO) {
            if (db.softDeleteAttachment(attId)) {
                _activeEntry.value = db.getEntry(entryId)
                _entries.value = db.listEntries(_searchQuery.value)
                _statusMessage.value = "Attachment removed."
            }
        }
    }

    fun saveSyncConfig(url: String, token: String, encKey: String) {
        viewModelScope.launch(Dispatchers.IO) {
            db.saveSyncConfig(url, token, encKey)
            _syncConfig.value = db.getSyncConfig()
            _statusMessage.value = if (encKey.isNotEmpty()) "Saved sync settings (E2EE enabled)." else "Saved sync settings."
        }
    }

    fun syncNow(fullSync: Boolean = false) {
        if (_isSyncing.value) return
        _isSyncing.value = true
        viewModelScope.launch {
            val res = withContext(Dispatchers.IO) {
                syncClient.syncNow(fullSync)
            }
            _syncConfig.value = withContext(Dispatchers.IO) { db.getSyncConfig() }
            _entries.value = withContext(Dispatchers.IO) { db.listEntries(_searchQuery.value) }
            _trashEntries.value = withContext(Dispatchers.IO) { db.listTrashEntries() }
            val cur = _activeEntry.value
            if (cur != null) {
                _activeEntry.value = withContext(Dispatchers.IO) { db.getEntry(cur.id) }
            }
            _statusMessage.value = res.message
            _isSyncing.value = false
        }
    }
}
