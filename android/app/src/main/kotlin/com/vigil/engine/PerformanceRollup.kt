package com.vigil.engine

import java.util.Locale
import kotlin.math.round

/** Only these fields can leave the app. Never forward raw logs, argv, a PID or a path. */
internal object PerformanceSchema {
    private val privateText = Regex("""(?i)(?:[/\\:@?#=]|https?|\b(?:[a-f0-9]{16,}|\d{7,})\b)""")
    private val spaces = Regex("""\s+""")
    fun label(s: String?): String? {
        val value = s?.trim()?.takeIf { it.isNotEmpty() && it.length <= 128 } ?: return null
        if (privateText.containsMatchIn(value) || value.any { it.isISOControl() }) return null
        return spaces.replace(value, " ").take(80).trimEnd().takeUnless { it.endsWithHighSurrogate() }
    }
    private fun String.endsWithHighSurrogate() = isNotEmpty() && last().isHighSurrogate()
    fun game(title: String?, exe: String): String {
        fun clean(s: String) = label(s.removeSuffix(".exe").removeSuffix(".EXE"))
        val filename = exe.substringAfterLast('/').substringAfterLast('\\')
        return title?.let(::clean) ?: clean(filename) ?: "unknown"
    }
    fun socFamily(maker: String?, model: String?, board: String?): String {
        val s = listOfNotNull(maker, model, board).joinToString(" ").lowercase(Locale.ROOT)
        return when {
            listOf("qualcomm", "qcom", "snapdragon").any(s::contains) ||
                Regex("""\b(?:msm|sdm|sm)\d{3,}""").containsMatchIn(s) -> "qualcomm"
            listOf("mediatek", "dimensity").any(s::contains) ||
                Regex("""\bmt\d{4}""").containsMatchIn(s) -> "mediatek"
            "tensor" in s || "google" in s -> "google"
            "exynos" in s || "samsung" in s || "s5e" in s -> "samsung"
            "kirin" in s || "hisilicon" in s -> "hisilicon"
            "unisoc" in s || "spreadtrum" in s -> "unisoc"
            else -> "other"
        }
    }
    fun api(id: Int?) = when (id) {
        1 -> "ddraw"; 2 -> "opengl"; 3 -> "vulkan"; 9 -> "d3d9"; 11 -> "d3d11"; 12 -> "d3d12"
        else -> null
    }

    private val common = listOf("report_ver", "build_no", "game_name", "device_model", "soc_name",
        "soc_family", "gpu_name", "graphics_api")
    private val groups = mapOf(
        "vigil_session" to listOf("duration_s", "outcome", "first_frame_ms", "active_s", "base_fps",
            "output_fps", "zero_frame_s", "mean_p95_ms", "max_frame_ms", "gpu_ms", "cpu_cores",
            "cpu_pct", "gpu_pct", "fg_active", "fast_profile", "render_w", "render_h"),
        "vigil_hardware" to listOf("device_brand", "sdk_int", "ram_mib", "online_cores", "cpu_clusters",
            "peak_mhz", "peak_rss_mib", "peak_swap_mib", "peak_vk_mib", "peak_thermal", "peak_battery_c",
            "peak_adpf_threads", "main_cpu_pct", "main_ready_pct", "present_cpu_pct", "present_ready_pct", "storage_kind"),
        "vigil_pipeline" to listOf("pipe_count", "pipe_ms", "pipe_errors", "spv_hits", "spv_misses", "pipe_reuse",
            "demand_count", "demand_ms", "queue_peak", "compiler_threads", "d12_spv_ms", "outcome"),
        "vigil_failure" to listOf("duration_s", "outcome", "exit_status", "start_error", "first_frame_ms",
            "peak_rss_mib", "peak_swap_mib", "peak_vk_mib", "peak_thermal", "pipe_errors", "base_fps",
            "fast_profile", "storage_kind", "render_w", "render_h", "guest_exit", "phase")
    )
    private val labels = setOf("game_name", "device_model", "soc_name", "soc_family", "gpu_name",
        "graphics_api", "outcome", "device_brand", "cpu_clusters", "storage_kind", "phase")
    // Console tools and secondary launchers may legitimately exit with no
    // frames. Preserve their actual status without counting a game as played.
    fun outcome(exit: String, guestCode: Long, displayed: Boolean) = when {
        exit != "exit" -> exit
        guestCode > 0 -> "guest_error"
        !displayed -> "no_frame"
        else -> exit
    }
    fun events(values: Map<String, Any>): Map<String, Map<String, Any>> {
        val failed = values["outcome"] in setOf("crash", "native_crash", "anr", "low_memory",
            "signal", "signal_9", "start_failed", "guest_error", "initialization_failed", "interrupted", "no_frame") ||
            ((values["pipe_errors"] as? Number)?.toLong() ?: 0L) > 0L
        return buildMap {
            for ((name, keys) in groups) {
                if (name == "vigil_failure" && !failed) continue
                if (name == "vigil_pipeline" && values["pipe_count"] !is Number) continue
                val filtered = buildMap<String, Any> {
                    for (key in common + keys) {
                        val v = values[key] ?: continue
                        if (key in labels) (v as? String)?.let { label(it) }?.let { put(key, it) }
                        else if (v is Number && v.toDouble().isFinite()) put(key, v)
                    }
                }
                put(name, filtered)
            }
        }
    }
}

internal class PerformanceRollup {
    private class Mean {
        var sum = 0.0
        var weight = 0L
        fun add(value: Double?, dt: Long) {
            if (value == null || !value.isFinite() || value < 0) return
            sum += value * dt
            weight += dt
        }
        fun value() = if (weight == 0L) null else round(sum / weight * 100.0) / 100.0
    }
    private val base = Mean()
    private val shown = Mean()
    private val p95 = Mean()
    private val cpu = Mean()
    private val cores = Mean()
    private val gpu = Mean()
    private val busy = Mean()
    private val main = Mean()
    private val mainReady = Mean()
    private val present = Mean()
    private val presentReady = Mean()
    private val fields = mutableMapOf<String, Any>()
    private var zero = 0L
    private var generated = false
    private fun peak(key: String, value: Number?) {
        if (value == null || !value.toDouble().isFinite()) return
        val old = fields[key] as? Number
        if (old == null || old.toDouble() < value.toDouble()) fields[key] = value
    }
    fun compiler(counter: LongArray?, model: String?) {
        PerformanceSchema.label(model)?.let { fields["gpu_name"] = it }
        if (counter == null || counter.size < 11 || counter.any { it < 0 }) return
        // Order is shared with engine/gpu_compile_stats.h. Timers sum across workers.
        fields["pipe_count"] = counter[0]
        fields["pipe_ms"] = counter[1] / 1e6
        fields["pipe_errors"] = counter[2]
        fields["spv_hits"] = counter[3]
        fields["spv_misses"] = counter[4]
        fields["pipe_reuse"] = counter[5]
        fields["demand_count"] = counter[6]
        fields["demand_ms"] = counter[7] / 1e6
        fields["queue_peak"] = counter[8]
        fields["compiler_threads"] = counter[9]
        fields["d12_spv_ms"] = counter[10] / 1e6
    }
    fun sample(dt: Long, framesStarted: Boolean, fps: Double, output: Double?, fg: Boolean,
               frame95: Double?, worst: Double?, load: Double, online: Long, gpuMs: Double?, gpuBusy: Int?,
               rssKib: Long?, swapKib: Long?, vkBytes: Long?, status: Int?, battery: Double?, hints: Int,
               api: Int?, mhz: Int?, primary: Pair<Double,Double>? = null, presenter: Pair<Double,Double>? = null) {
        PerformanceSchema.api(api)?.let { fields["graphics_api"] = it }
        if (online > 0) fields["online_cores"] = online
        peak("peak_rss_mib", rssKib?.takeIf { it > 0 }?.div(1024))
        peak("peak_swap_mib", swapKib?.takeIf { it >= 0 }?.div(1024))
        peak("peak_vk_mib", vkBytes?.takeIf { it > 0 }?.div(1048576))
        peak("peak_thermal", status?.takeIf { it in 0..6 })
        peak("peak_battery_c", battery?.takeIf { it in -40.0..100.0 })
        peak("peak_adpf_threads", hints.takeIf { it > 0 })
        peak("peak_mhz", mhz?.takeIf { it in 1..15000 })
        if (dt !in 1..10000 || !framesStarted || !fps.isFinite() || fps < 0) return
        base.add(fps, dt)
        if (fps == 0.0) zero += dt
        generated = generated || fg
        shown.add(output, dt)
        p95.add(frame95, dt)
        peak("max_frame_ms", worst?.takeIf { it > 0 })
        cores.add(load / 100, dt)
        if (online > 0) cpu.add((load / online).coerceAtMost(100.0), dt)
        gpu.add(gpuMs, dt)
        busy.add(gpuBusy?.takeIf { it in 0..100 }?.toDouble(), dt)
        main.add(primary?.first, dt)
        mainReady.add(primary?.second, dt)
        present.add(presenter?.first, dt)
        presentReady.add(presenter?.second, dt)
    }
    fun values(): Map<String,Any> = fields.toMutableMap().apply {
        if (base.weight > 0) {
            put("active_s", base.weight / 1000.0)
            put("zero_frame_s", zero / 1000.0)
            put("fg_active", if (generated) 1L else 0L)
            if (generated) shown.value()?.let { put("output_fps", it) }
            for ((key, value) in mapOf("base_fps" to base, "mean_p95_ms" to p95, "cpu_cores" to cores,
                "cpu_pct" to cpu, "gpu_ms" to gpu, "gpu_pct" to busy, "main_cpu_pct" to main,
                "main_ready_pct" to mainReady, "present_cpu_pct" to present, "present_ready_pct" to presentReady))
                value.value()?.let { put(key, it) }
        }
    }
}
