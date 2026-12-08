package io.github.markxyang.goosediary.data

import android.content.Context
import androidx.work.Constraints
import androidx.work.CoroutineWorker
import androidx.work.ExistingPeriodicWorkPolicy
import androidx.work.NetworkType
import androidx.work.PeriodicWorkRequestBuilder
import androidx.work.WorkManager
import androidx.work.WorkerParameters
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.util.concurrent.TimeUnit

/**
 * Periodic background sync worker powered by Android WorkManager.
 * Runs incremental SyncClient.syncNow(fullSync = false) when network constraints are satisfied.
 */
class AutoSyncWorker(
    appContext: Context,
    params: WorkerParameters
) : CoroutineWorker(appContext, params) {

    override suspend fun doWork(): Result = withContext(Dispatchers.IO) {
        val db = DiaryDatabase(applicationContext)
        try {
            val cfg = db.getSyncConfig()
            if (cfg.remoteUrl.isBlank()) {
                return@withContext Result.success()
            }
            val sync = SyncClient(db)
            val res = sync.syncNow(fullSync = false)
            if (res.ok) Result.success() else Result.retry()
        } catch (_: Exception) {
            Result.retry()
        } finally {
            db.close()
        }
    }
}

object AutoSyncScheduler {
    private const val WORK_NAME = "goosediary_periodic_sync"

    fun apply(context: Context, enabled: Boolean, wifiOnly: Boolean, intervalMinutes: Long = 60L) {
        val wm = WorkManager.getInstance(context)
        if (!enabled) {
            wm.cancelUniqueWork(WORK_NAME)
            return
        }
        val safeMinutes = intervalMinutes.coerceAtLeast(15L)
        val constraints = Constraints.Builder()
            .setRequiredNetworkType(if (wifiOnly) NetworkType.UNMETERED else NetworkType.CONNECTED)
            .build()

        val req = PeriodicWorkRequestBuilder<AutoSyncWorker>(safeMinutes, TimeUnit.MINUTES)
            .setConstraints(constraints)
            .build()

        wm.enqueueUniquePeriodicWork(WORK_NAME, ExistingPeriodicWorkPolicy.UPDATE, req)
    }
}
