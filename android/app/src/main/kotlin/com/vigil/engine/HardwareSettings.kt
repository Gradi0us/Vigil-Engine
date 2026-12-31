package com.vigil.engine

import android.app.Activity
import android.content.Context
import android.view.Gravity
import android.widget.LinearLayout
import android.widget.TextView

internal data class HardwareOptions(
    val gpu: String, val cpu: String, val cores: Int, val avx: Boolean,
    val disabled: Int = 0, val strict: Boolean = false
) {
    fun environment(): Map<String, String> = buildMap {
        if (gpu in gpuModes && gpu != "auto") put("VG_GPU_PROFILE", gpu)
        when (cpu) {
            "compat" -> put("VG_AVX", "0")
            "avx2" -> put("VG_AVX", "1")
            "custom" -> {
                put("VG_AVX", if (avx) "1" else "0")
                if (cores in 1..64) put("VG_CPU_CORES", cores.toString())
                // VG_AVX=0 already suppresses FMA3/F16C. Preserve saved choices for the next AVX session.
                val mask = disabled and (if (avx) 15 else 12)
                if (mask != 0) put("VG_CPU_DISABLE", mask.toString())
                if (strict) put("VG_TSO_STRICT", "1")
            }
        }
    }
    companion object {
        val gpuModes = listOf("auto", "native", "virtual", "compat")
        val cpuModes = listOf("auto", "compat", "avx2", "custom")
        val isaBits = listOf("FMA3" to 1, "F16C" to 2, "BMI1" to 4, "BMI2" to 8)
    }
}

internal object HardwareSettings {
    private const val GPU = "hw.gpu"
    private const val CPU = "hw.cpu"
    private const val CORES = "hw.cores"
    private const val AVX = "hw.avx"
    private const val DISABLED = "hw.disabled"
    private const val STRICT = "hw.strict"
    private fun limit() = Runtime.getRuntime().availableProcessors().coerceIn(1, 64)
    fun read(c: Context) = Store.prefs(c).run {
        HardwareOptions(
            getString(GPU, null)?.takeIf { it in HardwareOptions.gpuModes } ?: "auto",
            getString(CPU, null)?.takeIf { it in HardwareOptions.cpuModes } ?: "auto",
            getInt(CORES, 0).coerceIn(0, limit()), getBoolean(AVX, true),
            getInt(DISABLED, 0) and 15, getBoolean(STRICT, false))
    }
    fun reset(c: Context) = Store.prefs(c).edit().remove(GPU).remove(CPU).remove(CORES).remove(AVX)
        .remove(DISABLED).remove(STRICT).remove("opt.cpu.cache").apply()

    fun show(a: Activity, parent: LinearLayout) {
        val box = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }
        parent.addView(box, LinearLayout.LayoutParams(-1, -2))
        fun dp(n: Int) = (n * a.resources.displayMetrics.density + .5f).toInt()
        fun t(vi: String, en: String) = Look.t(vi, en)
        val auto = t("Tự động", "Auto")
        val compat = t("Tương thích", "Compatibility")
        fun draw() {
            box.removeAllViews()
            val state = read(a)
            fun select(title: String, names: List<String>, current: Int, save: (Int) -> Unit) {
                val row = LinearLayout(a).apply {
                    gravity = Gravity.CENTER_VERTICAL
                    minimumHeight = dp(48)
                    background = Look.press(dp(12).toFloat(), Look.round(0x14FFFFFF, dp(12).toFloat()))
                    setPadding(dp(14), dp(8), dp(14), dp(8))
                    addView(TextView(a).apply {
                        text = title
                        textSize = 15f
                        setTextColor(Look.TEXT)
                    }, LinearLayout.LayoutParams(0, -2, 1f))
                    addView(TextView(a).apply {
                        text = names[current] + "  ›"
                        textSize = 14f
                        gravity = Gravity.END
                        setTextColor(Look.TEAL)
                    }, LinearLayout.LayoutParams(0, -2, 1.4f))
                    contentDescription = title + ", " + names[current]
                    setOnClickListener {
                        GlassDialog(a).setTitle(title).setSingleChoiceItems(names.toTypedArray(), current) { dialog, index ->
                            dialog.dismiss()
                            if (index != current) { save(index); draw() }
                        }.show()
                    }
                }
                box.addView(row, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(6) })
            }
            val prefs = Store.prefs(a)
            select(t("Tệp tạm", "Temporary files"), listOf(auto, t("Bộ nhớ trong", "Internal storage"), t("Ổ rời OTG", "External storage")), TempStorage.modes.indexOf(TempStorage.mode(a))) {
                prefs.edit().putString(TempStorage.KEY, TempStorage.modes[it]).apply()
            }
            TempStorage.panel(a, box)
            select("GPU", listOf(auto, "Native GPU", "Vigil Virtual GPU", compat), HardwareOptions.gpuModes.indexOf(state.gpu)) {
                prefs.edit().putString(GPU, HardwareOptions.gpuModes[it]).apply()
            }
            select("CPU x64", listOf(auto, t("Tương thích · Không AVX", "Compatibility · No AVX"),
                t("Hiệu năng · AVX2", "Performance · AVX2"), t("Tùy chỉnh", "Custom")), HardwareOptions.cpuModes.indexOf(state.cpu)) {
                prefs.edit().putString(CPU, HardwareOptions.cpuModes[it]).apply()
            }
            if (state.cpu == "custom") {
                select(t("Số lõi hiển thị", "Reported cores"), listOf(auto) + (1..limit()).map { it.toString() }, state.cores) {
                    prefs.edit().putInt(CORES, it).apply()
                }
                val toggle = listOf(t("Tắt", "Off"), t("Bật", "On"))
                select("AVX / AVX2", toggle, if (state.avx) 1 else 0) {
                    prefs.edit().putBoolean(AVX, it == 1).apply()
                }
                for ((name, bit) in HardwareOptions.isaBits) {
                    if (!state.avx && bit <= 2) continue
                    select(name, toggle, if ((state.disabled and bit) == 0) 1 else 0) { index ->
                        val next = if (index == 1) state.disabled and bit.inv() else state.disabled or bit
                        prefs.edit().putInt(DISABLED, next).apply()
                    }
                }
                select(t("Thứ tự bộ nhớ", "Memory ordering"), listOf(auto, t("Nghiêm ngặt", "Strict")), if (state.strict) 1 else 0) {
                    prefs.edit().putBoolean(STRICT, it == 1).apply()
                }
            }
            val cache = listOf(null, false, true)
            select(t("Bộ nhớ đệm JIT", "JIT disk cache"), listOf(auto, t("Tắt", "Off"), t("Bật", "On")),
                cache.indexOf(Store.optChoice(a, "cpu.cache"))) {
                Store.setOpt(a, "cpu.cache", cache[it])
            }
            box.addView(TextView(a).apply {
                text = t("Tự lưu. Mở lại máy PC để áp dụng. GPU ảo vẫn dùng Vulkan của điện thoại.",
                    "Saved automatically. Restart the PC to apply. Virtual GPUs still use the phone’s Vulkan driver.")
                textSize = 12.5f
                setTextColor(Look.DIM)
                setPadding(dp(4), dp(8), dp(4), dp(12))
            })
        }
        draw()
        SystemHealth.add(a, parent)
    }
}
