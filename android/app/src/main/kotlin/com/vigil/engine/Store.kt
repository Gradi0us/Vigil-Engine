package com.vigil.engine

import android.content.Context
import android.content.SharedPreferences
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** Thư mục và lựa chọn của app. Chỉ tiến trình chính ghi; tiến trình :engine nhận mọi thứ qua run.env và Intent. */
object Store {
    fun prefs(c: Context): SharedPreferences = c.getSharedPreferences("vigil", Context.MODE_PRIVATE)
    fun root(c: Context) = File(c.filesDir, "c").apply { mkdirs() }                       // ổ C:
    fun games(c: Context) = File(c.filesDir, "games").apply { mkdirs() }                  // game đã chép vào app: đọc nhanh nhất, không qua lớp FUSE
    fun outside(c: Context) = File(c.getExternalFilesDir(null) ?: c.filesDir, "exe").apply { mkdirs() } // chép bằng adb hoặc cáp USB
    fun samples(c: Context) = File(c.filesDir, "tu-kiem").apply { mkdirs() }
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

    fun screen(c: Context): String = prefs(c).getString("screen", "1280x720") ?: "1280x720"
    fun extra(c: Context): String = prefs(c).getString("extra", "") ?: ""

    // ---- công tắc tối ưu: chỉ lưu những cái người dùng đổi khác mặc định ----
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

    /** Biến môi trường cho một lần chạy. Phần gõ tay đứng sau nên thắng. */
    fun env(c: Context): LinkedHashMap<String, String> {
        val e = LinkedHashMap<String, String>()
        val tmp = tmp(c).path
        e["HOME"] = tmp; e["TMPDIR"] = tmp
        e["VIGIL_CHILD"] = runner(c).path                                                 // CreateProcess mở tiến trình con bằng tệp này
        e["VIGIL_SCREEN"] = screen(c)
        e["VIGIL_STATS"] = "1"
        optString(c).takeIf { it.isNotEmpty() }?.let { e["VIGIL_OPT"] = it }
        for (w in extra(c).split(' ', '\n')) { val at = w.indexOf('='); if (at > 0 && !w.startsWith("--")) w.substring(0, at).let { k -> e[k] = if (k == "VIGIL_OPT" && e[k] != null) e[k] + ";" + w.substring(at + 1) else w.substring(at + 1) } }
        return e
    }
    fun flags(c: Context): List<String> = extra(c).split(' ', '\n').filter { it.startsWith("--") }
}
