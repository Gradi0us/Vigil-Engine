package com.vigil.engine

import android.app.Activity
import android.content.Context
import android.os.Environment
import android.system.Os
import android.system.OsConstants
import android.widget.LinearLayout
import android.widget.TextView
import java.io.File
import java.util.Locale
import kotlin.concurrent.thread

internal object TempStorage {
    const val KEY = "storage.temp.mode"
    val modes = listOf("auto", "internal", "external")
    const val GIB = 1L shl 30
    private const val NAME = "vigil-win-temp"
    private const val AGE = 7L * 86400000
    fun mode(c: Context) = Store.prefs(c).getString(KEY, "auto")?.takeIf { it in modes } ?: "auto"

    fun preferExternal(mode: String, local: Long, remote: Long): Boolean =
        remote >= 5 * GIB && (mode == "external" || (mode == "auto" && local < 15 * GIB && remote > local))

    // A drive can disappear while Android is enumerating the other volumes.
    internal fun rankedCaches(caches: Array<out File?>, spaceIfMounted: (File) -> Long?) =
        caches.filterNotNull().mapNotNull { cache ->
            runCatching { spaceIfMounted(cache) }.getOrNull()?.let { cache to it }
        }.sortedByDescending { it.second }.map { it.first }

    private fun removable(c: Context) = rankedCaches(
        runCatching { c.externalCacheDirs }.getOrNull().orEmpty()
    ) { cache ->
        if (Environment.isExternalStorageRemovable(cache) &&
            Environment.getExternalStorageState(cache) == Environment.MEDIA_MOUNTED &&
            cache.path.startsWith("/storage/") && cache.canonicalFile == cache
        ) cache.usableSpace else null
    }

    // Chỉ đổi TMP/TEMP của Windows, không chuyển dữ liệu, thư viện hay cache gốc của Android.
    fun configure(c: Context, env: MutableMap<String,String>, mode: String) {
        env.remove("VG_TEMP_DIR")
        if (mode == "internal") return
        val local = c.filesDir.usableSpace
        if (mode == "auto" && local >= 15 * GIB) return
        for (cache in removable(c)) {
            val dir = File(cache, NAME)
            val ready = runCatching {
                if (!preferExternal(mode, local, cache.usableSpace)) return@runCatching false
                if (!(dir.isDirectory || dir.mkdirs()) || dir.canonicalFile != dir) return@runCatching false
                val probe = File.createTempFile("vg-", ".probe", dir)
                try {
                    probe.writeBytes(byteArrayOf(37))
                    check(probe.readBytes().contentEquals(byteArrayOf(37)))
                } finally { check(probe.delete()) }
                true
            }.getOrDefault(false)
            if (ready) {
                env["VG_TEMP_DIR"] = dir.path
                return
            }
        }
    }

    private fun space(bytes: Long): String {
        val description = when {
            bytes < 5 * GIB -> Look.t("Rất thấp", "Critical")
            bytes < 15 * GIB -> Look.t("Thấp", "Low")
            else -> ""
        }
        return String.format(Locale.US, "%.1f GiB %s", bytes.toDouble() / GIB, description).trimEnd()
    }

    fun panel(a: Activity, box: LinearLayout) {
        val label = TextView(a).apply {
            textSize = 13f
            setTextColor(Look.TEXT)
            val p = (resources.displayMetrics.density * 12).toInt()
            setPadding(p,p,p,p)
            text = Look.t("Đang kiểm tra bộ nhớ…", "Checking storage…")
        }
        box.addView(label)
        fun refresh(clean: Boolean) {
            label.isEnabled = false
            val chosen = mode(a)
            thread(name="vigil-temp",isDaemon=true) {
                val c = a.applicationContext
                val result = runCatching {
                    val local = c.filesDir.usableSpace
                    val disks = removable(c)
                    var bytes = 0L
                    var old = 0L
                    val cutoff = System.currentTimeMillis() - AGE
                    for (base in disks) {
                        val dir = File(base, NAME)
                        if (dir.canonicalFile != dir) continue
                        for (file in dir.listFiles().orEmpty()) {
                            val st = runCatching { Os.lstat(file.path) }.getOrNull() ?: continue
                            if (!OsConstants.S_ISREG(st.st_mode)) continue
                            val stale = st.st_mtime > 0 && st.st_mtime < cutoff / 1000 && file.extension.equals("tmp", true)
                            if (clean && stale && dir.canonicalFile == dir && file.delete()) continue
                            bytes += st.st_size
                            if (stale) old += st.st_size
                        }
                    }
                    val available = disks.firstOrNull()?.usableSpace ?: 0L
                    val warning = if (chosen == "external" && !preferExternal(chosen, local, available))
                        Look.t("\nỔ rời chưa sẵn sàng. Dùng bộ nhớ trong.", "\nExternal storage unavailable. Using internal.") else ""
                    val desc = Look.t("Trong máy", "Internal") + "  " + space(local) +
                        "\nOTG  " + (if (disks.isEmpty()) Look.t("Chưa gắn", "Disconnected") else space(available)) +
                        "\n" + Look.t("Tệp tạm OTG", "OTG temporary files") + "  " + android.text.format.Formatter.formatFileSize(c, bytes) +
                        warning + if (old>0) Look.t(" · Dọn tệp cũ", " · Clear old files") else ""
                    desc to old
                }.getOrElse { Look.t("Không đọc được ổ", "Storage unavailable") to 0L }
                a.runOnUiThread {
                    if (a.isFinishing || a.isDestroyed) return@runOnUiThread
                    label.text = result.first
                    label.isEnabled = result.second > 0
                    label.setOnClickListener {
                        GlassDialog(a).setTitle(Look.t("Dọn tệp tạm OTG", "Clear temporary OTG files"))
                            .setMessage(Look.t("Đóng game trước khi dọn. Chỉ xóa tệp .tmp trên 7 ngày trong cache OTG riêng của Vigil.",
                                "Close games first. Only .tmp files older than 7 days in Vigil’s dedicated external cache are removed."))
                            .setNegativeButton(Look.t("Hủy", "Cancel"), null)
                            .setPositiveButton(Look.t("Dọn", "Clear")) { d,_ -> d.dismiss(); refresh(true) }.show()
                    }
                }
            }
        }
        refresh(false)
    }
}
