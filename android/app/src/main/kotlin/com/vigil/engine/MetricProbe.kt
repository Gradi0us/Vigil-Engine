package com.vigil.engine

import android.os.Process
import android.system.Os
import android.system.OsConstants
import android.util.SparseLongArray
import java.io.File
import java.io.FileInputStream

internal class MetricProbe {
    private fun value(f: File) = runCatching { f.bufferedReader().use { it.readLine()?.trim() } }.getOrNull()
    private val policies = File("/sys/devices/system/cpu/cpufreq").listFiles().orEmpty()
        .filter { it.name.removePrefix("policy").toIntOrNull() != null }
        .sortedBy { it.name.removePrefix("policy").toInt() }
    fun clocks() = policies.joinToString(" ") {
        val khz = value(File(it, "scaling_cur_freq"))?.toLongOrNull()
            ?: value(File(it, "cpuinfo_cur_freq"))?.toLongOrNull()
        it.name.removePrefix("policy") + ":" + (khz?.takeIf { k -> k > 0 }?.div(1000) ?: "n/a")
    }.ifEmpty { "n/a" }

    private val loads = buildList {
        add(File("/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage"))
        File("/sys/class/devfreq").listFiles()?.filter { it.name.contains("gpu", true) }
            ?.forEach { add(File(it, "load")) }
    }.filter { it.canRead() }
    fun busy() = loads.firstNotNullOfOrNull { f ->
        val raw = value(f) ?: return@firstNotNullOfOrNull null
        if (f.name == "load" && '%' !in raw) return@firstNotNullOfOrNull null
        raw.substringBefore('%').trim().toIntOrNull()?.takeIf { it in 0..100 }
    }

    fun memory(pss: Boolean = true): Map<String, Long> {
        val result = mutableMapOf<String, Long>()
        for (path in listOf("status", "smaps_rollup")) {
            if (!pss && path == "smaps_rollup") continue
            runCatching {
                File("/proc/self/$path").forEachLine { line ->
                    val key = line.substringBefore(':')
                    if (key == "VmRSS" || key == "VmSwap" || key == "VmSize" || key == "Pss")
                        line.substringAfter(':').trim().substringBefore(' ').toLongOrNull()?.let { result[key] = it }
                }
            }
        }
        return result
    }

    private val tasks = File("/proc/self/task")
    private val hz = Os.sysconf(OsConstants._SC_CLK_TCK)
    private var prev = SparseLongArray()
    private var next = SparseLongArray()
    private val buf = ByteArray(1024)
    private val ids = IntArray(3)
    private val hot = LongArray(3)
    var running: Int? = null
        private set
    var count: Int? = null
        private set

    // stat: sau dấu ')' cuối là trạng thái, rồi tới trường 4..15.
    private fun ticks(id: Int): Long? {
        val n = runCatching { FileInputStream("$tasks/$id/stat").use { it.read(buf) } }.getOrNull() ?: return null
        var i = n - 1
        while (i >= 0 && buf[i].toInt() != 41) i--
        if (i < 0 || i + 4 >= n) return null
        if (buf[i + 2].toInt() == 82) running = running?.plus(1)
        i += 4
        repeat(10) {
            while (i < n && buf[i].toInt() != 32) i++
            i++
        }
        var sum = 0L
        repeat(2) {
            if (i >= n || buf[i].toInt() !in 48..57) return null
            var v = 0L
            while (i < n && buf[i].toInt() in 48..57) v = v * 10 + buf[i++].toInt() - 48
            sum += v
            i++
        }
        return sum
    }

    fun threads(elapsed: Long, main: Int, render: Int): String {
        hot.fill(0)
        next.clear()
        val names = tasks.list()
        count = names?.size?.minus(1)?.takeIf { it >= 0 }
        running = if (names == null) null else 0
        val self = Process.myTid()
        for (name in names.orEmpty()) {
            val id = name.toIntOrNull() ?: continue
            if (id == self) continue
            val t = ticks(id) ?: continue
            next.put(id, t)
            val delta = t - prev.get(id, t)
            val pos = hot.indexOfFirst { it < delta }
            if (pos < 0) continue
            for (j in hot.lastIndex downTo pos + 1) {
                hot[j] = hot[j - 1]
                ids[j] = ids[j - 1]
            }
            hot[pos] = delta
            ids[pos] = id
        }
        if (next.size() == 0 || next.size() != count) running = null
        val tmp = prev
        prev = next
        next = tmp
        if (elapsed <= 0 || hz <= 0) return "n/a"
        return buildList {
            for (i in hot.indices) {
                if (hot[i] == 0L) break
                val id = ids[i]
                val label = when (id) {
                    main -> if (main == render) Look.t("Game+Vẽ", "Game+Draw") else "Game"
                    render -> Look.t("Vẽ", "Draw")
                    else -> value(File(tasks, "$id/comm"))?.take(10)?.map {
                        if (it.isLetterOrDigit() || it in "._-") it else '_'
                    }?.joinToString("") ?: "T"
                }
                val pct = (hot[i] * 100000.0 / hz / elapsed).toInt()
                add("$label#$id $pct%")
            }
        }.joinToString("  ").ifEmpty { "n/a" }
    }
}
