package com.vigil.engine

import android.app.ActivityManager
import android.app.ApplicationExitInfo
import android.content.Context
import android.os.Build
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
    private val descriptions = mapOf(
        "hello" to "Start and close a minimal program",
        "cpu" to "Integer, SSE and floating-point instructions",
        "toan" to "C math functions",
        "crt" to "C runtime",
        "threads" to "Threads, locks and clocks",
        "seh" to "Windows exception handling",
        "files" to "Files, folders and memory mapping",
        "sys" to "Memory, registry and system information",
        "proc" to "Child processes",
        "com" to "COM and strings",
        "sec" to "Encryption and certificates",
        "net" to "Local networking",
        "gui" to "Windows and messages",
        "chu" to "Fonts",
        "dialog" to "Dialog boxes",
        "snd" to "Audio",
        "ram" to "Memory release and low-memory alerts",
        "nhan2" to "Additional Windows kernel functions",
        "cuaso2" to "Additional window and shell functions",
        "mang2" to "Secure connections, certificates and encryption",
        "msvcp" to "Visual C++ runtime",
        "mf" to "Video playback",
        "msvc" to "Visual C++ executable",
        "khoi" to "CPU-rendered cube",
        "vkinfo" to "Device Vulkan driver",
        "hlsl" to "HLSL shader compilation",
        "dxgi" to "Direct3D display interface",
        "d8" to "Direct3D 8 and DirectDraw",
        "d9" to "Direct3D 9",
        "d3dx" to "D3DX 9",
        "luoi" to "D3DX meshes and skeletons",
        "d2d" to "Direct2D, DirectWrite and images",
        "gl" to "OpenGL",
        "d10" to "Direct3D 10",
        "d11" to "Direct3D 11",
        "d12" to "Direct3D 12",
        "dstorage" to "DirectStorage reads directly into GPU memory",
        "vkcube" to "Spinning Vulkan cube",
        "d3d9cube" to "Spinning Direct3D 9 cube",
        "d3d11cube" to "Spinning Direct3D 11 cube",
        "d3d11luong" to "Multithreaded Direct3D 11",
        "d3d12cube" to "Spinning Direct3D 12 cube",
    )

    fun items(dir: File): List<Item> {
        val list = File(dir, "danh-sach.txt")
        if (!list.isFile) return emptyList()
        return list.readLines().filter { it.isNotBlank() && !it.startsWith("#") }.mapNotNull {
            val f = it.split('|')
            if (f.size < 5) null else Item(f[0], f[1] == "mau", f[2].toLongOrNull() ?: 120, f[3].split(' ').filter { a -> a.isNotEmpty() }, Look.t(f[4], descriptions[f[0]] ?: f[0]))
        }
    }
    fun device(c: Context) = DeviceReport.device(c)

    /** Vì sao các tiến trình chơi game trước đó kết thúc, theo sổ của Android: tự thoát, lỗi, hay bị máy giết vì thiếu bộ nhớ. */
    fun exits(c: Context): String {
        if (Build.VERSION.SDK_INT < 30) return ""
        val names = mapOf(ApplicationExitInfo.REASON_EXIT_SELF to Look.t("tự thoát", "exited"), ApplicationExitInfo.REASON_SIGNALED to Look.t("bị tín hiệu", "stopped by signal"), ApplicationExitInfo.REASON_LOW_MEMORY to Look.t("MÁY GIẾT VÌ THIẾU BỘ NHỚ", "out of memory"), ApplicationExitInfo.REASON_CRASH to Look.t("lỗi Kotlin", "Kotlin crash"), ApplicationExitInfo.REASON_CRASH_NATIVE to Look.t("LỖI TRONG ENGINE HOẶC DRIVER", "engine or driver crash"),
            ApplicationExitInfo.REASON_ANR to Look.t("đứng hình (ANR)", "not responding (ANR)"), ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE to Look.t("máy giết vì dùng quá nhiều", "stopped for excessive resource use"), ApplicationExitInfo.REASON_USER_REQUESTED to Look.t("người dùng tắt", "closed by user"))
        return c.getSystemService(ActivityManager::class.java).getHistoricalProcessExitReasons(null, 0, 8).filter { it.processName.endsWith(":engine") }.joinToString("") {
            "  ${SimpleDateFormat("dd/MM HH:mm:ss", Locale.US).format(Date(it.timestamp))}  ${names[it.reason] ?: Look.t("lý do ${it.reason}", "reason ${it.reason}")}, ${Look.t("mã", "code")} ${it.status}, ${it.pss / 1024} MB ${it.description ?: ""}\n"
        }.let { if (it.isEmpty()) "" else Look.t("Các lần chơi trước kết thúc:\n$it", "Previous sessions:\n$it") }
    }

    fun run(c: Context, stopped: () -> Boolean, say: (String) -> Unit): File {
        val dir = unpack(c); val items = items(dir)
        val sum = StringBuilder(device(c)); val more = StringBuilder()
        val file = File(Store.results(c), "tu-kiem-${Store.stamp()}.txt")
        fun save() = file.writeText(Look.t("$sum\n======== chi tiết ========\n$more", "$sum\n======== details ========\n$more"))
        val runner = Store.runner(c)
        if (!runner.canExecute()) sum.append(Look.t("LỖI: không thấy ${runner.path}. Bản dựng thiếu chương trình chạy, xem mục Lỗi hay gặp\n", "Error: ${runner.path} not found. This build is missing the runner. See troubleshooting.\n"))
        val env = Store.env(c)
        val probe = Runner.program(File(c.applicationInfo.nativeLibraryDir, "libvigilprobe.so"), emptyList(), env, c.filesDir, 20)
        more.append(Look.t("== dò máy (mã ", "== device check (code ")).append(probe.code).append(")\n").append(EngineText.probe(probe.out)).append(probe.err).append(exits(c)).append('\n')
        if (items.isEmpty()) sum.append(Look.t("Bản cài này không kèm EXE thử: chạy android/gom_exe.sh rồi dựng lại\n", "No test programs included. Run android/gom_exe.sh and rebuild.\n"))
        var good = 0; var ran = 0
        for (t in items) {
            if (stopped()) { sum.append(Look.t("(dừng giữa chừng)\n", "(stopped early)\n")); break }
            val exe = File(dir, t.name + ".exe")
            if (!exe.isFile) { sum.append(Look.t("thiếu  ${t.name}\n", "missing  ${t.name}\n")); continue }
            say(Look.t("$sum\nđang chạy ${t.name}: ${t.what}", "$sum\nRunning ${t.name}: ${t.what}"))
            val extra = if (t.name != "pad") emptyMap() else { // tay cầm giả: chính EXE in ra kịch bản bấm nút
                val keys = File(dir, "pad.kich"); keys.writeText(Runner.exe(c, exe, listOf("--kich-ban"), emptyMap(), 60).out); mapOf("VIGIL_INPUT" to keys.path)
            }
            val r = Runner.exe(c, exe, t.args, extra, t.seconds)
            val want = File(dir, t.name + ".want")
            val ok = !r.cut && if (t.same) want.isFile && r.out.replace("\r", "") == want.readText() else r.ok
            ran++; if (ok) good++
            sum.append(String.format(Locale.US, Look.t("%s  %-12s %7.1f giây  %s%n", "%s  %-12s %7.1f s  %s%n"), if (ok) Look.t("đạt", "pass") else Look.t("SAI", "fail"), t.name, r.ms / 1000.0, if (r.cut) Look.t("quá giờ", "timed out") else if (ok) t.what else Look.t("mã thoát ${r.code}", "exit code ${r.code}")))
            more.append("== ").append(t.name).append(if (ok) Look.t(" đạt", " passed") else Look.t(" SAI", " failed")).append(Look.t(" (mã ", " (code ")).append(r.code).append(if (r.cut) Look.t(", quá giờ", ", timed out") else "").append(")\n")
            if (ok) more.append(r.out.trimEnd().lines().takeLast(2).joinToString("\n")).append('\n')
            else {
                more.append(r.out.lines().filter { it.contains("SAI") }.take(30).joinToString("\n")).append(Look.t("\n-- cuối phần in ra\n", "\n-- end of output\n")).append(r.out.takeLast(3000)).append(Look.t("\n-- lỗi\n", "\n-- errors\n")).append(r.err.takeLast(4000)).append('\n')
            }
            save()
        }
        sum.append(Look.t("$good/$ran đạt\n", "$good/$ran passed\n"))
        save()
        say(Look.t("$sum\nĐã ghi: ${file.path}", "$sum\nSaved to ${file.path}"))
        return file
    }
}
