package com.vigil.engine

import android.content.Context
import android.content.SharedPreferences
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** Thư mục và lựa chọn của app. Tiến trình :engine nhận cấu hình chạy qua run.env và Intent. */
object Store {
    // Tách riêng để không ghi đè các cài đặt khác khi đổi từ tiến trình :desk.
    @Suppress("DEPRECATION")
    private fun languages(c: Context) = c.getSharedPreferences("vigil-language", Context.MODE_MULTI_PROCESS)
    fun language(c: Context) = languages(c).getString("language", "system") ?: "system"
    fun setLanguage(c: Context, code: String) {
        languages(c).edit().putString("language", code).commit()
        Look.initLanguage(c)
    }

    fun prefs(c: Context): SharedPreferences = c.getSharedPreferences("vigil", Context.MODE_PRIVATE)
    fun root(c: Context) = File(c.filesDir, "c").apply { mkdirs() }                       // ổ C:
    fun games(c: Context) = File(c.filesDir, "games").apply { mkdirs() }                  // game đã chép vào app: đọc nhanh nhất, không qua lớp FUSE
    fun outside(c: Context) = File(c.getExternalFilesDir(null) ?: c.filesDir, "exe").apply { mkdirs() } // chép bằng adb hoặc cáp USB
    fun samples(c: Context) = File(c.filesDir, "tu-kiem").apply { mkdirs() }
    fun imports(c: Context) = File(c.filesDir, "imports").apply { mkdirs() }
    fun results(c: Context) = File(c.getExternalFilesDir(null) ?: c.filesDir, "ketqua").apply { mkdirs() }
    fun tmp(c: Context) = File(c.cacheDir, "tmp").apply { mkdirs() }
    fun envFile(c: Context) = File(c.filesDir, "run.env")
    fun lastRun(c: Context) = File(c.filesDir, "chay-gan-nhat.txt") // EXE toàn màn hình mở gần nhất, giờ của tệp là lúc mở
    fun deskEnv(c: Context) = File(c.filesDir, "desk.env")
    fun log(c: Context) = File(results(c), "nhat-ky.txt")
    fun runner(c: Context) = File(c.applicationInfo.nativeLibraryDir, "libvigilrun.so")
    fun stamp(): String = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(Date())

    fun folders(c: Context): List<File> = (prefs(c).getString("folders", "") ?: "").lines().filter { it.isNotBlank() }.map { File(it) }
    fun addFolder(c: Context, f: File) { prefs(c).edit().putString("folders", (folders(c).map { it.path } + f.path).distinct().joinToString("\n")).apply() }
    fun dropFolder(c: Context, f: File) { prefs(c).edit().putString("folders", folders(c).map { it.path }.filter { it != f.path }.joinToString("\n")).apply() }

    /** Các mốc độ phân giải cho chọn, từ nhẹ đến nét. */
    val SIZES = listOf("848x480", "960x540", "1152x648", "1280x720", "1440x810", "1600x900", "1920x1080", "2240x1260", "2560x1440")
    /** Cỡ người dùng chọn. */
    fun base(c: Context): String = prefs(c).getString("screen", "1280x720") ?: "1280x720"
    fun frame(c: Context): Int = prefs(c).run {
        getInt("frame", if (getBoolean("day", true)) 0 else 2).coerceIn(0, 2)
    }
    fun full(c: Context): Boolean = frame(c) != 2
    /** Cỡ màn hình đưa cho game: khi chọn đầy màn hình thì giữ chiều cao, chiều rộng theo tỉ lệ của máy để không còn dải đen. */
    fun screen(c: Context): String { val high = base(c).substringAfter('x').toIntOrNull() ?: 720; return if (full(c)) wide(c, high) else base(c) }
    fun wide(c: Context, high: Int): String {
        val m = c.resources.displayMetrics; val b = if (android.os.Build.VERSION.SDK_INT >= 30 && c is android.app.Activity)
            c.getSystemService(android.view.WindowManager::class.java).maximumWindowMetrics.bounds
        else android.graphics.Rect(0, 0, m.widthPixels, m.heightPixels)
        return "${maxOf(b.width(), b.height()) * high / minOf(b.width(), b.height()) / 8 * 8}x$high"
    }
    fun extra(c: Context): String = prefs(c).getString("extra", "") ?: ""

    // ---- công tắc tối ưu: chỉ lưu những cái người dùng đổi khác mặc định ----
    fun metricMode(c: Context): Int = prefs(c).let {
        it.getInt("metric", if (it.getBoolean("fps", false)) 1 else 0).coerceIn(0, 2)
    }
    fun metricLabels() = listOf(Look.t("Tắt", "Off"), Look.t("Gọn", "Compact"), Look.t("Đầy đủ", "Full"))
    fun fluid(c: Context) = if (prefs(c).getString("opt.hinh.fluid", null) == "2") 2 else 0
    fun flow(c: Context) = optChoice(c, "hinh.flow") == true
    fun setFlow(c: Context, on: Boolean) {
        setOpt(c, "hinh.flow", on)
        Engine.optSet("hinh.flow", on)
    }
    fun setFluid(c: Context, level: Int) {
        require(level == 0 || level == 2)
        prefs(c).edit().putString("opt.hinh.fluid", level.toString()).apply()
        Engine.optSet("hinh.fluid", level)
    }
    fun sharpness(c: Context) = prefs(c).getString("opt.hinh.net", null)?.toIntOrNull()?.takeIf { it in 0..3 } ?: 0
    fun setSharpness(c: Context, level: Int) {
        require(level in 0..3)
        prefs(c).edit().putString("opt.hinh.net", level.toString()).apply()
        Engine.optSet("hinh.net", level)
    }
    val ratios = listOf(50, 55, 67, 75, 85, 100)
    fun optics(c: Context) = prefs(c).getString("opt.hinh.optics", null)?.toIntOrNull()?.takeIf { it in 0..5 } ?: 0
    fun ratio(c: Context) = prefs(c).getString("opt.hinh.tile", null)?.toIntOrNull()?.takeIf { it in ratios } ?: 100
    fun setOptics(c: Context, mode: Int, ratio: Int) {
        require(mode in 0..5 && ratio in ratios)
        prefs(c).edit().apply {
            if (mode == 0) remove("opt.hinh.optics") else putString("opt.hinh.optics", mode.toString())
            if (ratio == 100) remove("opt.hinh.tile") else putString("opt.hinh.tile", ratio.toString())
        }.apply()
    }
    // Đọc cả phần gõ tay theo thứ tự engine nhận.
    fun renderRatio(options: String?): Int {
        var mode = 0
        var percent = 100
        for (item in options.orEmpty().split(';', ',', ' ', '\t', '\n', '\r')) {
            val value = item.substringAfter('=', "").takeIf { it.length in 1..3 && it.all { ch -> ch in '0'..'9' } }?.toIntOrNull()
            when (item.substringBefore('=').lowercase()) {
                "tat" -> if ('=' !in item) { mode = 0; percent = 100 }
                "hinh.optics" -> if (value != null && value in 0..5) mode = value
                "hinh.tile" -> if (value != null && value in ratios) percent = value
            }
        }
        return if (mode >= 2) percent else 100
    }
    fun renderSize(base: String, percent: Int): String {
        if (percent == 100) return base
        val w = base.substringBefore('x').toIntOrNull() ?: return base
        val h = base.substringAfter('x').toIntOrNull() ?: return base
        fun scaled(n: Int) = maxOf(2, (n * percent + 100) / 200 * 2)
        return "${scaled(w)}x${scaled(h)}"
    }
    fun compression(c: Context): Int = when (val v = prefs(c).all["opt.gpu.astc"]) {
        true -> 1
        else -> v?.toString()?.toIntOrNull()?.takeIf { it in 0..3 } ?: 0
    }
    fun setCompression(c: Context, level: Int) {
        require(level in 0..3)
        prefs(c).edit().apply {
            if (level == 0) remove("opt.gpu.astc") else putString("opt.gpu.astc", level.toString())
        }.apply()
    }
    fun optChoice(c: Context, name: String): Boolean? = if (name == "gpu.astc") compression(c).takeIf { it > 0 }?.let { true } else prefs(c).getString("opt.$name", null)?.let { it == "1" }
    fun setOpt(c: Context, name: String, on: Boolean?) { prefs(c).edit().apply { if (on == null) remove("opt.$name") else putString("opt.$name", if (on) "1" else "0") }.apply() }
    /** Mức hiệu năng cao: engine tự biết gồm những công tắc nào. Công tắc chỉnh riêng đứng sau nên vẫn thắng. */
    fun fast(c: Context): Boolean = prefs(c).getBoolean("cao", false)
    fun setFast(c: Context, on: Boolean) { prefs(c).edit().putBoolean("cao", on).apply() }
    fun optString(c: Context): String = (if (fast(c)) listOf("cao") else emptyList()).plus(prefs(c).all.keys.filter { it.startsWith("opt.") }.sorted().joinToString(";") { if (it == "opt.gpu.astc") "gpu.astc=${compression(c)}" else "${it.substring(4)}=${prefs(c).getString(it, "0")}" }).filter { it.isNotEmpty() }.joinToString(";")

    const val RAM = "VIGIL_RAM_MB"
    const val PAGE = "VIGIL_PAGE_MB"
    const val CACHE = "VIGIL_PAGE_CACHE_MB"
    const val GUARD = "VIGIL_PAGE_GUARD_GB"
    const val MBPS = "VIGIL_PAGE_MBPS"
    val memoryKeys = listOf(RAM, PAGE, CACHE, GUARD, MBPS)
    // Cùng 61 cặp (phút, byte) little-endian với nt_core_ghi.h.
    fun writtenGB(c: Context): Double? {
        val file = File(root(c), ".vigil/odia.gio")
        if (!file.exists() || file.length() == 0L) return 0.0
        return try {
            val bytes = ByteArray(61 * 16)
            if (file.length() != bytes.size.toLong()) return null
            file.inputStream().use { java.io.DataInputStream(it).readFully(bytes) }
            val buf = java.nio.ByteBuffer.wrap(bytes).order(java.nio.ByteOrder.LITTLE_ENDIAN)
            val minute = System.currentTimeMillis() / 60000
            var total = 0.0
            repeat(61) {
                val time = buf.long
                val n = buf.long
                if (n !in 0..(Long.MAX_VALUE / 32) || (n != 0L && time % 61 != it.toLong())) return null
                if (time >= minute - 59) total += n
            }
            total / (1L shl 30)
        } catch (_: java.io.IOException) { null }
    }
    fun memory(c: Context, key: String): Int {
        val value = prefs(c).getInt(key, 0)
        if (key != GUARD) return value
        return when (value) {
            -1 -> 120
            16, 32, 64, 120 -> value
            else -> 32
        }
    }
    fun memoryMax(info: android.app.ActivityManager.MemoryInfo): Int {
        val keep = maxOf(info.threshold, info.totalMem / 10, 1L shl 30)
        return ((info.totalMem - keep).coerceAtLeast(0L) shr 20).toInt().coerceAtMost(65536)
    }
    fun setMemory(c: Context, key: String?, value: Int = 0) {
        val edit = prefs(c).edit()
        if (key == null) memoryKeys.forEach { edit.remove(it) } else edit.putInt(key, value)
        if (key == PAGE || key == RAM && value > 0) edit.remove("opt.mem.odia")
        edit.apply()
        // deskRun dùng execv nên phải cập nhật cả môi trường màn hình nền đang mở.
        val current = env(c)
        for (name in memoryKeys) try {
            android.system.Os.setenv(name, current[name] ?: "0", true)
        } catch (e: android.system.ErrnoException) { android.util.Log.w("Vigil", name, e) }
    }

    /** Biến môi trường cho một lần chạy. Phần gõ tay đứng sau nên thắng. */
    fun env(c: Context): LinkedHashMap<String, String> {
        val e = LinkedHashMap<String, String>()
        e.putAll(MoiTruong.env)
        e.putAll(HardwareSettings.read(c).environment())
        // Map the actual system zone once per launch. A raw offset such as
        // "+07" is not a Windows time-zone key and cannot identify DST rules.
        android.icu.util.TimeZone.getWindowsID(java.util.TimeZone.getDefault().id)
            ?.takeIf { it.isNotBlank() && it.length < 128 }
            ?.let { e["VIGIL_TZ_KEY"] = it }
        // powrprof reads seconds. Do not modify the phone's timeout or
        // request write access. Some vendor profiles restrict this query.
        try {
            val ms = android.provider.Settings.System.getInt(
                c.contentResolver, android.provider.Settings.System.SCREEN_OFF_TIMEOUT, -1
            )
            if (ms >= 0) e["VIGIL_DISPLAY_IDLE_S"] = ((ms.toLong() + 999) / 1000).toString()
        } catch (_: SecurityException) { /* Setting is unavailable. */ }
        TempStorage.configure(c, e, TempStorage.mode(c))
        val tmp = tmp(c).path
        e["HOME"] = tmp; e["TMPDIR"] = tmp
        e["VIGIL_CHILD"] = runner(c).path                                                 // CreateProcess mở tiến trình con bằng tệp này
        DotNet.dir(c)?.let { e["VIGIL_MONO"] = it.path; e["VIGIL_CLR"] = "native" }       // lõi .NET tự viết, dùng thư viện lớp trong gói đi kèm; VIGIL_CLR=mono quay về Wine Mono
        e["VIGIL_SCREEN"] = screen(c)
        e["VIGIL_FRAME"] = frame(c).toString()
        e["VIGIL_STATS"] = "1"
        val info = android.app.ActivityManager.MemoryInfo()
        c.getSystemService(android.app.ActivityManager::class.java).getMemoryInfo(info)
        val ram = memory(c, RAM).coerceIn(0, memoryMax(info))
        val page = memory(c, PAGE)
        if (ram > 0) e[RAM] = ram.toString()
        if (page != 0) e[PAGE] = page.toString()
        if (page != -1) {
            if (memory(c, CACHE) > 0) e[CACHE] = memory(c, CACHE).toString()
            e[GUARD] = memory(c, GUARD).toString()
            e[MBPS] = memory(c, MBPS).toString()
        }
        e["VIGIL_LOW_BYTES"] = info.threshold.toString()
        optString(c).takeIf { it.isNotEmpty() }?.let { e["VIGIL_OPT"] = it }
        for (w in extra(c).split(' ', '\n')) { val at = w.indexOf('='); if (at > 0 && !w.startsWith("--")) w.substring(0, at).let { k -> e[k] = if (k == "VIGIL_OPT" && e[k] != null) e[k] + ";" + w.substring(at + 1) else w.substring(at + 1) } }
        return e
    }
    fun flags(c: Context): List<String> = extra(c).split(' ', '\n').filter { it.startsWith("--") }
}
