package com.vigil.engine

import android.app.ActivityManager
import android.app.ApplicationExitInfo
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.Process
import android.os.SystemClock
import android.util.Log
import org.json.JSONObject
import java.io.File
import java.util.UUID
import kotlin.concurrent.thread

/** The guest never loads the Firebase SDK. Desktop enables diagnostics explicitly.
 * Only the default process submits a finished, allowlisted report. */
internal object PerformanceReports {
    const val TITLE = "diagnosticTitle"
    private const val MAX_REPORTS = 8
    private const val MAX_BYTES = 16384L
    private const val TTL = 3 * 86400000L
    private fun dir(c: Context) = File(c.noBackupFilesDir, "vigil-reports")
    private fun permission(c: Context) = File(c.noBackupFilesDir, "diagnostics-enabled")
    fun available(c: Context) = c.packageName == "com.vigil.pc" && ReportDelivery.configured
    private fun generation(c: Context): String? = runCatching {
        if (!available(c)) return null
        permission(c).takeIf { it.length() == 36L }?.readText()
    }.getOrNull()
    fun enabled(c: Context) = generation(c) != null
    fun change(c: Context, allow: Boolean): Boolean {
        if (!available(c)) return false
        return runCatching {
            val file = permission(c)
            if (allow) {
                if (!enabled(c)) file.writeText(UUID.randomUUID().toString())
                check(enabled(c))
            } else {
                if (file.exists()) check(file.delete())
                dir(c).listFiles()?.forEach { it.delete() }
            }
            notify(c)
            true
        }.getOrDefault(false)
    }
    private fun notify(c: Context) {
        c.sendBroadcast(Intent(c, ReportReceiver::class.java))
    }
    private fun reports(c: Context) = dir(c).listFiles().orEmpty()
        .filter { it.isFile && it.name.matches(Regex("""run-\d+-\d+\.json""")) }
        .sortedByDescending { it.lastModified() }
    fun flushIfPending(c: Context) {
        runCatching { if (enabled(c) && reports(c).isNotEmpty()) notify(c) }
    }
    fun start(c: Context, title: String?, exe: String, width: Int, height: Int): PerformanceRun? {
        val grant = generation(c) ?: return null
        return runCatching {
            val app = c.applicationContext
            val now = System.currentTimeMillis()
            val pid = Process.myPid()
            val folder = dir(app).apply { mkdirs() }
            reports(app).drop(MAX_REPORTS-1).forEach { it.delete() }
            val target = File(folder, "run-$pid-$now.json")
            val payload = JSONObject().put("grant", grant).put("pid", pid).put("started", now)
            val info = ActivityManager.MemoryInfo()
            app.getSystemService(ActivityManager::class.java).getMemoryInfo(info)
            val vendor = if (Build.VERSION.SDK_INT >= 31) Build.SOC_MANUFACTURER else null
            val model = if (Build.VERSION.SDK_INT >= 31) Build.SOC_MODEL.takeUnless { it == Build.UNKNOWN } else null
            val fields = JSONObject().apply {
                put("report_ver", 1)
                @Suppress("DEPRECATION")
                put("build_no", app.packageManager.getPackageInfo(app.packageName, 0).longVersionCode)
                put("game_name", PerformanceSchema.game(title, exe))
                put("device_brand", PerformanceSchema.label(Build.MANUFACTURER))
                put("device_model", PerformanceSchema.label(Build.MODEL))
                put("soc_name", PerformanceSchema.label(model ?: Build.HARDWARE))
                put("soc_family", PerformanceSchema.socFamily(vendor,model,Build.HARDWARE))
                put("ram_mib", info.totalMem/1048576L)
                put("sdk_int", Build.VERSION.SDK_INT)
                put("render_w", width)
                put("render_h", height)
                put("fast_profile", if (Store.fast(c)) 1 else 0)
                put("storage_kind", when {
                    exe.startsWith("/storage/emulated/") || exe.startsWith("/sdcard/") ||
                        exe.startsWith("/data/") -> "internal"
                    exe.startsWith("/storage/") -> "removable"
                    else -> "other"
                })
            }
            payload.put("metrics", fields)
            PerformanceRun(payload) {
                if (generation(app) == grant) {
                    val bytes = payload.toString().toByteArray()
                    if (bytes.size <= MAX_BYTES) {
                        val tmp = File(folder, target.name + ".tmp")
                        try {
                            tmp.writeBytes(bytes)
                            if (generation(app) == grant) tmp.renameTo(target)
                        } finally { tmp.delete() }
                        if (generation(app) != grant) target.delete()
                    }
                }
            }.also { it.checkpoint() }
        }.getOrNull()
    }

    private fun classify(exit: ApplicationExitInfo?, fallback: String): String {
        if (fallback == "start_failed" || fallback == "user_exit" || exit == null || Build.VERSION.SDK_INT < 30) return fallback
        return when (exit.reason) {
            ApplicationExitInfo.REASON_CRASH -> "crash"
            ApplicationExitInfo.REASON_CRASH_NATIVE -> "native_crash"
            ApplicationExitInfo.REASON_LOW_MEMORY -> "low_memory"
            ApplicationExitInfo.REASON_ANR -> "anr"
            ApplicationExitInfo.REASON_INITIALIZATION_FAILURE -> "initialization_failed"
            ApplicationExitInfo.REASON_SIGNALED -> if (exit.status == 9) "signal_9" else "signal"
            ApplicationExitInfo.REASON_EXIT_SELF -> if (exit.status == 0) "exit" else "guest_error"
            ApplicationExitInfo.REASON_USER_REQUESTED -> "user_exit"
            else -> fallback
        }
    }

    // Process death can happen before a final checkpoint. Never infer LMK from signal 9.
    @Synchronized fun deliver(c: Context) {
        if (!available(c)) return
        val permission = generation(c)
        ReportDelivery.configure(c, permission != null)
        if (permission == null) return
        val am = c.getSystemService(ActivityManager::class.java)
        val current = am.runningAppProcesses?.filter { it.processName == c.packageName+":engine" }?.map { it.pid }
        val now = System.currentTimeMillis()
        reports(c).forEachIndexed { index, file ->
            if (index >= MAX_REPORTS || file.length() !in 1..MAX_BYTES || now - file.lastModified() > TTL) {
                file.delete()
                return@forEachIndexed
            }
            val saved = runCatching { JSONObject(file.readText()) }.getOrNull()
            if (saved == null || saved.optString("grant") != permission) {
                file.delete()
                return@forEachIndexed
            }
            val pid = saved.optInt("pid")
            val start = saved.optLong("started")
            if (current?.contains(pid) == true) return@forEachIndexed
            val exit = if (Build.VERSION.SDK_INT >= 30) runCatching {
                am.getHistoricalProcessExitReasons(c.packageName, pid, 8).firstOrNull {
                    it.pid == pid && it.processName == c.packageName+":engine" && it.timestamp in start..now
                }
            }.getOrNull() else null
            if (exit == null && !saved.has("ended") && (current == null || now-file.lastModified()<5000L)) return@forEachIndexed
            val fields = saved.optJSONObject("metrics") ?: return@forEachIndexed
            val values = fields.keys().asSequence().associateWith { fields.get(it) }.toMutableMap()
            val end = exit?.timestamp ?: saved.optLong("ended", file.lastModified())
            values["duration_s"] = (end-start).coerceAtLeast(0)/1000.0
            val fallback = saved.optString("outcome", "interrupted")
            val outcome = classify(exit, fallback)
            val guestCode = fields.optLong("guest_exit", -1)
            values["outcome"] = PerformanceSchema.outcome(outcome,guestCode,values.containsKey("first_frame_ms"))
            if (Build.VERSION.SDK_INT >= 30 && exit != null) values["exit_status"] = exit.status
            values["phase"] = if (values.containsKey("first_frame_ms")) "present" else "startup"
            val events = PerformanceSchema.events(values)
            if (generation(c) != permission) return
            ReportDelivery.submit(c, events)
            file.delete()
        }
    }
}

class ReportReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val task = goAsync()
        thread(name = "Vigil reports") {
            try { PerformanceReports.deliver(context.applicationContext) }
            catch (_: Exception) { Log.w("VigilReports", "Report delivery deferred") }
            finally { task.finish() }
        }
    }
}

internal class PerformanceRun(private val payload: JSONObject, private val save: () -> Unit) {
    private val values = PerformanceRollup()
    private val began = SystemClock.elapsedRealtime()
    private var last = began
    private var checkpointAt = began
    @Volatile private var first = -1L
    private var ended = false
    private var hardware = false
    private val metrics = payload.getJSONObject("metrics")
    private val lead = TaskTimes()
    private val render = TaskTimes()
    fun firstFrame() { if (first < 0) first = (SystemClock.elapsedRealtime()-began).coerceAtLeast(0) }

    // Called from the metric worker. Only read two scheduler counters instead
    // of enumerating and naming every thread in the app.
    @Synchronized fun sample(dt: Long, framesStarted: Boolean, fps: Double, shown: Double?, fg: Boolean,
        p95: Double?, worst: Double?, load: Double, cores: Long, gpu: Double?, busy: Int?, mem: Map<String,Long>,
        vk: Long?, thermal: Int?, battery: Double?, hints: Int, api: Int?, clocks: String, main: Int, present: Int) {
        if (ended) return
        runCatching {
            if (!hardware) {
                hardware = true
                metrics.put("cpu_clusters", clusters())
            }
            val now = SystemClock.elapsedRealtime()
            if (now-last > dt+1500) { lead.reset(); render.reset() }
            last = now
            val mhz = clocks.split(" ").mapNotNull { it.substringAfter(':',"").toIntOrNull() }.maxOrNull()
            values.sample(dt,framesStarted,fps,shown,fg,p95,worst,load,cores,gpu,busy,mem["VmRSS"],mem["VmSwap"],
                vk,thermal,battery,hints,api,mhz,lead.sample(main,dt),render.sample(present,dt))
            if (now-checkpointAt >= 12000 || (first >= 0 && !metrics.has("first_frame_ms"))) {
                checkpointAt = now
                checkpoint()
            }
        }
    }
    @Synchronized fun checkpoint(outcome: String? = null, code: Int? = null) {
        if (ended) return
        runCatching {
            if (first >= 0) metrics.put("first_frame_ms", first)
            if (outcome != null) {
                ended = true
                payload.put("outcome", outcome).put("ended", System.currentTimeMillis())
                Engine.guestExit().takeIf { it in 0..0xffffffffL }?.let { metrics.put("guest_exit", it) }
            }
            if (code != null) metrics.put("start_error", code)
            if (hardware || outcome != null) values.compiler(Engine.compileStats(), Engine.gpuModel())
            for ((key,v) in values.values()) metrics.put(key,v)
            save()
        }
    }

    private fun clusters(): String? = runCatching {
        File("/sys/devices/system/cpu/cpufreq").listFiles().orEmpty()
            .filter { it.name.matches(Regex("policy[0-9]+")) }
            .mapNotNull { p ->
                runCatching {
                    val count = File(p,"related_cpus").readText().trim().split(Regex("\\s+")).count { it.toIntOrNull()!=null }
                    val max = File(p,"cpuinfo_max_freq").readText().trim().toLong()/1000
                    if (count in 1..256 && max in 1..15000) max to count else null
                }.getOrNull()
            }.sortedByDescending { it.first }.joinToString("+") { it.second.toString()+"x"+it.first }.ifEmpty { null }
    }.getOrNull()

    private class TaskTimes {
        private var tid = 0
        private var prev = 0L
        private var ready = 0L
        fun reset() { tid = 0 }
        fun sample(id: Int, elapsed: Long): Pair<Double,Double>? {
            if (id <= 0 || elapsed <= 0) { reset(); return null }
            val pair = runCatching {
                val fields = File("/proc/self/task/$id/schedstat").readText().trim().split(' ')
                fields[0].toLong() to fields[1].toLong()
            }.getOrNull()
            if (pair == null) { reset(); return null }
            val (cpu, queue) = pair
            val result = if (tid == id && cpu >= prev && queue >= ready) {
                ((cpu-prev)/10000.0/elapsed).coerceAtMost(100.0) to
                    ((queue-ready)/10000.0/elapsed).coerceAtMost(100.0)
            } else null
            tid = id; prev = cpu; ready = queue
            return result
        }
    }
}
