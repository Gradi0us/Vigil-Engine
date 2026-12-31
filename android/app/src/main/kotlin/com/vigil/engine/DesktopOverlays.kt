package com.vigil.engine

import android.app.Activity
import android.app.ActivityManager
import android.content.Intent
import android.os.Build
import com.vigil.engine.Look.t
import java.io.File
import java.io.IOException

/** Sheets and menus share the activity window, so Android sends no window focus
 * change when they take over a held key or mouse button from Windows. */
internal class DesktopOverlays<T : Any>(private val releaseHardware: () -> Unit) {
    val visible get() = sheet != null || menu != null

    var sheet: T? = null
        set(value) {
            if (value != null && !visible) releaseHardware()
            field = value
        }

    var menu: T? = null
        set(value) {
            if (value != null && !visible) releaseHardware()
            field = value
        }
}

/** Giữ các chương trình đang mở khi người dùng sang app khác. */
class DeskKeep : KeepService() {
    override val screen get() = DesktopActivity::class.java
    override fun onTaskRemoved(i: Intent?) {
        if (i?.component?.className != null && i.component?.className != screen.name) return
        stopSelf()
        Engine.deskEnd()
    }
}

/** Chương trình toàn màn hình vừa kết thúc: tự đóng ngay hoặc gặp lỗi thì nói rõ, đừng để người dùng đoán. */
internal fun Activity.explainGameExit(explicitLaunch: Boolean) {
    if (Build.VERSION.SDK_INT < 30) return
    val note = Store.lastRun(this); val exe = File(try { note.readText() } catch (_: IOException) { return }); val from = note.lastModified()
    val end = getSystemService(ActivityManager::class.java).getHistoricalProcessExitReasons(packageName, 0, 8).firstOrNull { it.processName.endsWith(":engine") && it.timestamp > from } ?: return
    note.delete()
    // Không chặn lệnh chạy mới vì lỗi của phiên trước.
    if (explicitLaunch) return
    val secs = (end.timestamp - from) / 1000; val name = Programs.tidy(exe.nameWithoutExtension)
    val why = when (end.reason) {
        android.app.ApplicationExitInfo.REASON_LOW_MEMORY -> t("Máy hết RAM nên Android đã đóng chương trình. Đóng bớt app khác rồi mở lại.", "The phone ran out of memory, so Android closed the program. Close other apps and try again.")
        android.app.ApplicationExitInfo.REASON_CRASH_NATIVE, android.app.ApplicationExitInfo.REASON_CRASH, android.app.ApplicationExitInfo.REASON_ANR -> t("Chương trình gặp lỗi sau $secs giây.", "The program crashed after $secs seconds.")
        android.app.ApplicationExitInfo.REASON_SIGNALED -> if (end.status == 9) return else t("Chương trình gặp lỗi sau $secs giây.", "The program crashed after $secs seconds.")
        android.app.ApplicationExitInfo.REASON_EXIT_SELF -> { if (secs > 25 || end.status == 0) return; t("Chương trình tự đóng sau $secs giây.", "The program closed itself after $secs seconds.") }
        else -> return
    }
    val guard = if (end.reason == android.app.ApplicationExitInfo.REASON_EXIT_SELF)
        exe.parentFile?.listFiles()?.firstOrNull { it.isFile && it.name.endsWith(".sys", true) }?.name
    else null
    val more = if (guard == null) "" else "\n\n" + t(
        "Thư mục có tệp trình điều khiển Windows $guard. Chưa xác định chương trình có nạp tệp này hay vì sao chương trình thoát.",
        "The folder contains the Windows driver file $guard. Whether it was loaded and why the program exited are unknown."
    )
    runOnUiThread {
        if (!isFinishing && !isDestroyed) GlassDialog(this).setTitle(name).setMessage(why + more)
            .setPositiveButton(t("Đã hiểu", "OK"), null).show()
    }
}
