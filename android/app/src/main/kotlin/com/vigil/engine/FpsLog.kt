package com.vigil.engine

import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.os.Build
import android.os.PowerManager
import android.os.Process
import android.os.SystemClock
import java.io.File
import java.io.IOException
import java.util.Locale
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

internal class FpsLog(c: Context, exe: String, @Volatile var full: Boolean,
                     private val hints: () -> Int, private val report: PerformanceRun?,
                     private val hidden: Boolean, private val show: (List<MetricRow>) -> Unit) {
    private val file = File(Store.results(c), "fps-${File(exe).nameWithoutExtension.replace(',', '_')}-${Store.stamp()}.csv")
    private val rows = ArrayDeque<String>(600)
    private val buf = FloatArray(1024)
    private val power = c.getSystemService(PowerManager::class.java)
    private val app = c.applicationContext
    private val battery = IntentFilter(Intent.ACTION_BATTERY_CHANGED)
    private var batteryC: Double? = null
    private val probe by lazy { MetricProbe() }
    private val stats = android.system.Os.getenv("VIGIL_STATS") == "1"
    private val columns = (if (stats) ",gpu_ms,present_cpu_ms,present_ngu_ms,cho_gpu_ms" else "") +
        ",fluid_x,submitted_fps,cpu_pct,policy_mhz,running,threads_total,top_threads,gpu_busy_pct," +
        "vk_used_bytes,vk_held_bytes,pss_kib,rss_kib,virtual_kib,swap_kib,page_used_bytes,win_ram_bytes,win_swap_bytes,light_threshold" +
        (if (stats) "" else ",gpu_ms") + ",battery_c,mono_ns,online_cores"
    private var began = 0L
    private var last = 0L
    private var frames = 0L
    private var sent = -1L
    private var generated = -1L
    private var cpu = 0L
    private var room: Float? = null
    private var light: Float? = null
    private var nextHeat = 0L
    private val worker = Executors.newSingleThreadScheduledExecutor { Thread(it, "Vigil Metric") }

    fun start() {
        worker.scheduleWithFixedDelay({
            runCatching { tick() }.onFailure { android.util.Log.w("VigilMetric", "sample", it) }
        }, 0, if (hidden) 2500 else 1000, TimeUnit.MILLISECONDS)
    }

    fun stop() {
        worker.shutdownNow()
        flush()
    }

    @Synchronized fun flush() {
        if (rows.isEmpty()) return
        try {
            file.bufferedWriter().use { out ->
                out.write("giay,fps,trung_binh_ms,p95_ms,lau_nhat_ms,muc_nhiet,suc_nong,luong_goi_y,hut_tieng,do_tre_tieng_ms$columns\n")
                rows.forEach { out.write(it) }
            }
        } catch (_: IOException) { }
    }

    private fun tick() {
        val now = SystemClock.elapsedRealtime()
        val monoNs = System.nanoTime()
        val dt = now - last
        val total = Engine.frames()
        val submitted = Engine.submitted()
        val spent = Process.getElapsedCpuTime()
        val n = Engine.gaps(buf)
        val times = Engine.timings()
        val fps = (total - frames) * 1000.0 / dt
        val shown = if (sent >= 0 && submitted >= sent) (submitted - sent) * 1000.0 / dt else null
        val load = (spent - cpu) * 100.0 / dt
        frames = total
        sent = submitted
        cpu = spent
        last = now
        val data = Engine.metric()
        val counter = data?.getOrNull(7)?.toLong() ?: -1L
        val hasGenerated = generated >= 0 && counter > generated
        generated = counter
        if (began == 0L) {
            began = now
            if (!hidden) probe.threads(0, 0, 0)
            return
        }
        // Thứ tự bên j_metric: Vulkan dùng/giữ, tệp trang, RAM/swap Windows, TID game/trình khung.
        fun nativeValue(i: Int) = data?.getOrNull(i)?.toLong()?.takeUnless { i in 0..1 && it < 0L }
        val main = nativeValue(5)?.toInt() ?: 0
        val present = nativeValue(6)?.toInt() ?: 0
        val top = if (hidden) "" else probe.threads(dt, main, present)
        val clocks = probe.clocks()
        val busy = probe.busy()
        val mem = probe.memory(pss = !hidden)
        val status = runCatching { power?.currentThermalStatus }.getOrNull()?.takeIf { it in 0..6 }
        if (now >= nextHeat) {
            nextHeat = now + 10000
            // Sticky system snapshot on the metrics worker. No active receiver,
            // shell access, or per-frame temperature query. This is the battery.
            batteryC = runCatching {
                val info = app.registerReceiver(null, battery)
                batteryDegrees(info?.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, Int.MIN_VALUE))
            }.getOrNull()
            if (Build.VERSION.SDK_INT >= 30)
                room = runCatching { power?.getThermalHeadroom(10) }.getOrNull()?.takeIf { it.isFinite() && it >= 0 }
            if (Build.VERSION.SDK_INT >= 35)
                light = runCatching { power?.getThermalHeadroomThresholds()?.get(PowerManager.THERMAL_STATUS_LIGHT) }
                    .getOrNull()?.takeIf { it.isFinite() && it > 0 }
        }
        buf.sort(0, n)
        var sum = 0.0
        for (i in 0 until n) sum += buf[i]
        val mean = if (n > 0) sum / n else null
        val p95 = if (n > 0) buf[(95 * n - 1) / 100] else null
        val worst = if (n > 0) buf[n - 1] else null
        val gpu = times?.getOrNull(0)?.takeIf { it >= 0 }
        fun fmt(v: Number?, digits: Int = 1) = v?.let { String.format(Locale.US, "%.${digits}f", it.toDouble()) } ?: "n/a"
        val cores = android.system.Os.sysconf(android.system.OsConstants._SC_NPROCESSORS_ONLN)
        if (worker.isShutdown) return
        report?.sample(dt, total > 0, fps, shown, hasGenerated, p95?.toDouble(), worst?.toDouble(), load,
            cores, gpu, busy, mem, nativeValue(0), status, batteryC, hints(), nativeValue(8)?.toInt(),
            clocks, main, present)
        if (hidden) return
        val out = metricRows(full, load, cores, clocks, busy, nativeValue(0), mem["VmRSS"],
            mem["VmSwap"], fps, shown.takeIf { hasGenerated }, nativeValue(8)?.toInt(), status, batteryC)
        val sound = Engine.sound()
        val row = buildList<Any?> {
            addAll(listOf((now - began) / 1000, fmt(fps), fmt(mean, 2), fmt(p95, 2), fmt(worst, 2),
                status, fmt(room, 2), hints(), sound?.getOrNull(0), fmt(sound?.getOrNull(2)?.div(48.0))))
            if (stats) repeat(4) { add(fmt(times?.getOrNull(it)?.takeIf { v -> v >= 0 }, 3)) }
            addAll(listOf(if (submitted >= 0) 2 else 0, fmt(shown), fmt(load), clocks, probe.running, probe.count,
                top, busy, nativeValue(0), nativeValue(1), mem["Pss"], mem["VmRSS"], mem["VmSize"], mem["VmSwap"],
                nativeValue(2), nativeValue(3), nativeValue(4), light))
            if (!stats) add(fmt(gpu, 3))
            add(fmt(batteryC))
            add(monoNs)
            add(cores.takeIf { it > 0 })
        }.joinToString(",", postfix = "\n") { it?.toString() ?: "n/a" }
        synchronized(this) {
            if (worker.isShutdown) return
            if (rows.size == 600) rows.removeFirst()
            rows.addLast(row)
        }
        show(out)
    }

    companion object {
        /** Tóm tắt một tệp FPS: bỏ 5 giây đầu vì lúc đó còn đang mở. */
        fun summary(f: File): String {
            val rows = f.readLines().drop(6).mapNotNull { r ->
                val fields = r.split(',', limit = 5)
                val fps = fields.getOrNull(1)?.toDoubleOrNull() ?: return@mapNotNull null
                val p95 = fields.getOrNull(3)?.toDoubleOrNull() ?: return@mapNotNull null
                if (fps > 0) fps to p95 else null
            }
            if (rows.size < 5) return Look.t("${f.name}: chưa đủ 10 giây để tính", "${f.name}: need at least 10 seconds of data")
            val fps = rows.map { it.first }.sorted()
            return String.format(Locale.US, Look.t("%s%n%d giây, trung bình %.1f FPS, 5%% giây tệ nhất %.1f FPS, p95 khung %.1f ms", "%s%n%d seconds, %.1f FPS on average, 5th percentile %.1f FPS, p95 frame time %.1f ms"), f.name, rows.size, fps.average(), fps[fps.size / 20], rows.map { it.second }.average())
        }
    }
}
