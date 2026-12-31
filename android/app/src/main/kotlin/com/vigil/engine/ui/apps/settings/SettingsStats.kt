package com.vigil.engine.ui.apps.settings

import android.app.ActivityManager
import android.content.Context
import android.os.Build
import android.os.Environment
import android.system.Os
import android.system.OsConstants
import android.text.format.Formatter
import android.view.InputDevice
import com.vigil.engine.*
import com.vigil.engine.Look.t
import java.io.File
import java.util.concurrent.CancellationException

internal fun checkpoint() {
    if (Thread.currentThread().isInterrupted) throw CancellationException()
}

internal data class MemoryStats(val max: Int, val free: Long, val total: Int, val written: Double?) {
    fun choices(row: Setting, current: Int): List<Option> {
        val ram = row.id == Store.RAM
        val limit = if (ram) max.toLong() else free
        val list = row.options.filter { (it.value as Int) <= limit }.toMutableList()
        if (ram && current in 1..max && list.none { it.value == current }) list.add(Option(current, Words("$current MB")))
        if (ram && max > 0) list.add(Option("custom", Words("Tự nhập", "Custom")))
        return list
    }

    fun detail(id: String, value: Int) = when (id) {
        Store.RAM -> {
            val used = if (value <= 0) max else minOf(value, max)
            t("Game tối đa $used MB · Android còn ${total - used} MB",
                "Game up to $used MB · ${total - used} MB left for Android")
        }
        Store.PAGE -> if (value > free) t("Thiếu chỗ cho $value MB. Hãy chọn mức thấp hơn.",
            "Not enough space for $value MB. Choose a smaller size.") else ""
        "written" -> written?.let { "%.2f GB".format(it) } ?: "—"
        else -> ""
    }
}

private fun ram(c: Context) = ActivityManager.MemoryInfo().also {
    c.getSystemService(ActivityManager::class.java).getMemoryInfo(it)
}

internal fun memoryStats(c: Context): MemoryStats {
    val m = ram(c)
    return MemoryStats(Store.memoryMax(m), ((c.filesDir.usableSpace shr 20) - 2048).coerceAtLeast(0),
        (m.totalMem shr 20).toInt(), Store.writtenGB(c))
}

private fun size(n: Long) = "%.1f GiB".format(n.toDouble() / TempStorage.GIB)

@Suppress("DEPRECATION")
internal fun about(c: Context): Map<String, String> {
    val chip = if (Build.VERSION.SDK_INT >= 31) Build.SOC_MODEL else Build.HARDWARE
    val m = ram(c)
    val version = c.packageManager.getPackageInfo(c.packageName, 0).versionName
    return mapOf("device" to "${Build.MODEL} · $chip · Android ${Build.VERSION.RELEASE}",
        "version" to "Vigil PC $version · Windows 10 · 64-bit · 19045",
        "physical" to t("Còn trống ", "Free ") + size(m.availMem) + " / " + size(m.totalMem),
        "free" to t("Còn trống ", "Free ") + size(c.filesDir.usableSpace))
}

internal fun devices() = InputDevice.getDeviceIds().asSequence().mapNotNull(InputDevice::getDevice)
    .filter { !it.isVirtual && (it.supportsSource(InputDevice.SOURCE_GAMEPAD) ||
        it.supportsSource(InputDevice.SOURCE_MOUSE) || it.supportsSource(InputDevice.SOURCE_JOYSTICK) ||
        it.keyboardType == InputDevice.KEYBOARD_TYPE_ALPHABETIC) }
    .joinToString("\n") { it.name }.ifBlank { t("Chưa thấy thiết bị", "No devices detected") }

internal fun disks(c: Context): String {
    val rows = Otg.disks(c).map { disk ->
        checkpoint()
        val state = if (disk.dir == null) t("Chưa đọc được", "Not readable")
            else t("Còn trống ", "Free ") + size(disk.free) + " / " + size(disk.total)
        val users = if (disk.by.isNotEmpty()) t("Đang mở · ", "In use · ") + disk.by.joinToString()
            else if (disk.dir != null) t("Chưa dùng", "Not in use") else ""
        listOf(disk.name, state, users).filter(String::isNotBlank).joinToString(" · ")
    }
    return (rows + Otg.gadgets(c)).joinToString("\n").ifEmpty { t("Chưa cắm gì", "Nothing plugged in") }
}

internal data class Temporary(val summary: String, val stale: Long)

// Cùng giới hạn với TempStorage.panel. Không theo liên kết, không đi vào thư mục con.
internal fun temporary(c: Context, clean: Boolean): Temporary {
    val local = c.filesDir.usableSpace
    val disks = TempStorage.rankedCaches(c.externalCacheDirs) {
        if (Environment.isExternalStorageRemovable(it) &&
            Environment.getExternalStorageState(it) == Environment.MEDIA_MOUNTED &&
            it.path.startsWith("/storage/") && it.canonicalFile == it) it.usableSpace else null
    }
    val cutoff = (System.currentTimeMillis() - 7L * 86400000) / 1000
    var old = 0L
    var bytes = 0L
    for (disk in disks) {
        checkpoint()
        val dir = File(disk, "vigil-win-temp")
        if (dir.canonicalFile != dir) continue
        for (file in dir.listFiles().orEmpty()) {
            checkpoint()
            val st = runCatching { Os.lstat(file.path) }.getOrNull() ?: continue
            if (!OsConstants.S_ISREG(st.st_mode)) continue
            val stale = st.st_mtime in 1L until cutoff && file.extension.equals("tmp", true)
            if (clean && stale && dir.canonicalFile == dir && file.delete()) continue
            bytes += st.st_size
            if (stale) old += st.st_size
        }
    }
    val remote = disks.firstOrNull()?.usableSpace
    val mode = TempStorage.mode(c)
    val warning = if (mode == "external" && !TempStorage.preferExternal(mode, local, remote ?: 0))
        t("\nỔ rời chưa sẵn sàng. Dùng bộ nhớ trong.", "\nExternal drive unavailable. Using internal storage.") else ""
    return Temporary(t("Trong máy · ", "Internal · ") + size(local) + "   OTG · " +
        (remote?.let(::size) ?: t("Chưa gắn", "Disconnected")) + "\n" +
        t("Tệp tạm · ", "Temporary files · ") + Formatter.formatFileSize(c, bytes) + warning, old)
}

internal data class PackageState(val item: Component, val installed: Boolean, val owned: Boolean)

internal fun components(c: Context, drive: GameDrive): List<PackageState> {
    val records = MoiTruong.records(c, drive)
    return MoiTruong.catalog(c).map { item ->
        checkpoint()
        PackageState(item, item.detected(c, drive), MoiTruong.owned(c, item, records.optJSONObject(item.id), drive))
    }.sortedByDescending { it.installed }
}

internal fun report(c: Context): String {
    val body = DeviceReport.device(c) + EngineText.report(Engine.optReport()?.toString(Charsets.UTF_8).orEmpty())
    val file = File(Store.results(c), "bang-${Store.stamp()}.txt")
    file.writeText(body)
    return t("Đã ghi ", "Saved ") + file.name
}
