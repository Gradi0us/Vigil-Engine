package com.vigil.engine

import android.app.ActivityManager
import android.app.ApplicationExitInfo
import android.content.Context
import android.os.Build
import android.os.PowerManager
import android.system.Os
import android.system.OsConstants
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** Chạy các EXE thử đóng gói trong assets/tu-kiem (gom_exe.sh gom chúng từ `make guest`) rồi ghi một tệp để gửi lại. */
object SelfTest {
    class Item(val name: String, val same: Boolean, val seconds: Long, val args: List<String>, val what: String)

    /** Giải nén bộ thử ra thư mục của app, một lần cho mỗi bản cài. */
    fun unpack(c: Context): File {
        val dir = Store.samples(c); val mark = File(dir, "ban.txt")
        val version = c.packageManager.getPackageInfo(c.packageName, 0).lastUpdateTime.toString()
        if (mark.isFile && mark.readText() == version) return dir
        for (n in c.assets.list("tu-kiem") ?: emptyArray()) c.assets.open("tu-kiem/$n").use { i -> File(dir, n).outputStream().use { i.copyTo(it) } }
        mark.writeText(version)
        return dir
    }
    fun items(dir: File): List<Item> {
        val list = File(dir, "danh-sach.txt")
        if (!list.isFile) return emptyList()
        return list.readLines().filter { it.isNotBlank() && !it.startsWith("#") }.mapNotNull {
            val f = it.split('|')
            if (f.size < 5) null else Item(f[0], f[1] == "mau", f[2].toLongOrNull() ?: 120, f[3].split(' ').filter { a -> a.isNotEmpty() }, f[4])
        }
    }
    fun device(c: Context): String {
        val b = StringBuilder()
        b.append("Vigil Engine ").append(c.packageManager.getPackageInfo(c.packageName, 0).versionName).append('\n')
        b.append("Máy: ").append(Build.MANUFACTURER).append(' ').append(Build.MODEL).append(", Android ").append(Build.VERSION.RELEASE).append(" (API ").append(Build.VERSION.SDK_INT).append(")\n")
        if (Build.VERSION.SDK_INT >= 31) b.append("Chip: ").append(Build.SOC_MANUFACTURER).append(' ').append(Build.SOC_MODEL).append('\n')
        b.append("Nhân: ").append(Os.uname().release).append(", trang nhớ ").append(Os.sysconf(OsConstants._SC_PAGESIZE)).append(" byte, ").append(Runtime.getRuntime().availableProcessors()).append(" nhân CPU\n")
        val power = c.getSystemService(PowerManager::class.java)
        b.append("Nhiệt: mức ").append(power.currentThermalStatus).append(if (power.isPowerSaveMode) ", ĐANG TIẾT KIỆM PIN" else "").append('\n')
        return b.toString()
    }

    /** Vì sao các tiến trình chơi game trước đó kết thúc, theo sổ của Android: tự thoát, lỗi, hay bị máy giết vì thiếu bộ nhớ. */
    fun exits(c: Context): String {
        if (Build.VERSION.SDK_INT < 30) return ""
        val names = mapOf(ApplicationExitInfo.REASON_EXIT_SELF to "tự thoát", ApplicationExitInfo.REASON_SIGNALED to "bị tín hiệu", ApplicationExitInfo.REASON_LOW_MEMORY to "MÁY GIẾT VÌ THIẾU BỘ NHỚ", ApplicationExitInfo.REASON_CRASH to "lỗi Kotlin", ApplicationExitInfo.REASON_CRASH_NATIVE to "LỖI TRONG ENGINE HOẶC DRIVER",
            ApplicationExitInfo.REASON_ANR to "đứng hình (ANR)", ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE to "máy giết vì dùng quá nhiều", ApplicationExitInfo.REASON_USER_REQUESTED to "người dùng tắt")
        return c.getSystemService(ActivityManager::class.java).getHistoricalProcessExitReasons(null, 0, 8).filter { it.processName.endsWith(":engine") }.joinToString("") {
            "  ${SimpleDateFormat("dd/MM HH:mm:ss", Locale.US).format(Date(it.timestamp))}  ${names[it.reason] ?: "lý do ${it.reason}"}, mã ${it.status}, ${it.pss / 1024} MB ${it.description ?: ""}\n"
        }.let { if (it.isEmpty()) "" else "Các lần chơi trước kết thúc:\n$it" }
    }

    fun run(c: Context, stopped: () -> Boolean, say: (String) -> Unit): File {
        val dir = unpack(c); val items = items(dir)
        val sum = StringBuilder(device(c)); val more = StringBuilder()
        val file = File(Store.results(c), "tu-kiem-${Store.stamp()}.txt")
        fun save() = file.writeText("$sum\n======== chi tiết ========\n$more")
        val runner = Store.runner(c)
        if (!runner.canExecute()) sum.append("LỖI: không thấy ${runner.path}. Bản dựng thiếu chương trình chạy, xem mục Lỗi hay gặp\n")
        val env = Store.env(c)
        val probe = Runner.program(File(c.applicationInfo.nativeLibraryDir, "libvigilprobe.so"), emptyList(), env, c.filesDir, 20)
        more.append("== dò máy (mã ").append(probe.code).append(")\n").append(probe.out).append(probe.err).append(exits(c)).append('\n')
        if (items.isEmpty()) sum.append("Bản cài này không kèm EXE thử: chạy android/gom_exe.sh rồi dựng lại\n")
        var good = 0; var ran = 0
        for (t in items) {
            if (stopped()) { sum.append("(dừng giữa chừng)\n"); break }
            val exe = File(dir, t.name + ".exe")
            if (!exe.isFile) { sum.append("thiếu  ${t.name}\n"); continue }
            say("$sum\nđang chạy ${t.name}: ${t.what}")
            val extra = if (t.name != "pad") emptyMap() else { // tay cầm giả: chính EXE in ra kịch bản bấm nút
                val keys = File(dir, "pad.kich"); keys.writeText(Runner.exe(c, exe, listOf("--kich-ban"), emptyMap(), 60).out); mapOf("VIGIL_INPUT" to keys.path)
            }
            val r = Runner.exe(c, exe, t.args, extra, t.seconds)
            val want = File(dir, t.name + ".want")
            val ok = !r.cut && if (t.same) want.isFile && r.out.replace("\r", "") == want.readText() else r.ok
            ran++; if (ok) good++
            sum.append(String.format(Locale.US, "%s  %-12s %7.1f giây  %s%n", if (ok) "đạt" else "SAI", t.name, r.ms / 1000.0, if (r.cut) "quá giờ" else if (ok) t.what else "mã thoát ${r.code}"))
            more.append("== ").append(t.name).append(if (ok) " đạt" else " SAI").append(" (mã ").append(r.code).append(if (r.cut) ", quá giờ" else "").append(")\n")
            if (ok) more.append(r.out.trimEnd().lines().takeLast(2).joinToString("\n")).append('\n')
            else {
                more.append(r.out.lines().filter { it.contains("SAI") }.take(30).joinToString("\n")).append("\n-- cuối phần in ra\n").append(r.out.takeLast(3000)).append("\n-- lỗi\n").append(r.err.takeLast(4000)).append('\n')
            }
            save()
        }
        sum.append("$good/$ran đạt\n")
        save()
        say("$sum\nĐã ghi: ${file.path}")
        return file
    }
}
