package com.vigil.engine

import android.content.Context
import android.os.Build
import android.os.PowerManager
import android.os.SystemClock
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.util.Locale

/** Đọc nhịp khung từ engine, hiện lên góc màn hình, và ghi mỗi giây một dòng: tiến trình tắt ngang cũng không mất số đã đo. */
class FpsLog(private val c: Context, exe: String) {
    private val power = c.getSystemService(PowerManager::class.java)
    private val out: FileOutputStream? = try {
        FileOutputStream(File(Store.results(c), "fps-${File(exe).nameWithoutExtension.replace(',', '_')}-${Store.stamp()}.csv"))
    } catch (_: IOException) { null }
    private val buf = FloatArray(512)
    private val second = ArrayList<Float>()
    private val began = SystemClock.elapsedRealtime()
    private var last = began; private var frames = 0L; private var room = Float.NaN; private var ticks = 0
    private var sent = Engine.submitted()
    var line = "-- FPS"; private set

    private val stats = Store.env(c)["VIGIL_STATS"] == "1"
    private val columns = if (stats) ",gpu_ms,present_cpu_ms,present_ngu_ms,cho_gpu_ms" else ""
    init { write("giay,fps,trung_binh_ms,p95_ms,lau_nhat_ms,muc_nhiet,suc_nong,luong_goi_y,hut_tieng,do_tre_tieng_ms$columns\n") }
    private fun write(s: String) { try { out?.write(s.toByteArray()) } catch (_: IOException) { } }

    /** Gọi chừng hai lần mỗi giây. */
    fun tick(hinted: Int) {
        while (true) { val n = Engine.gaps(buf); for (i in 0 until n) second.add(buf[i]); if (n < buf.size) break }
        val now = SystemClock.elapsedRealtime()
        if (now - last < 1000) return
        val total = Engine.frames(); val fps = (total - frames) * 1000.0 / (now - last)
        val submitted = Engine.submitted()
        val rate = if (submitted >= 0 && sent >= 0)
            String.format(Locale.US, Look.t("%.0f → %.0f FPS (thật → đã nộp)", "%.0f → %.0f FPS (rendered → submitted)"), fps, (submitted - sent) * 1000.0 / (now - last))
        else String.format(Locale.US, Look.t("%.0f FPS thật", "%.0f rendered FPS"), fps)
        sent = submitted
        frames = total; last = now
        if (Build.VERSION.SDK_INT >= 30 && ticks++ % 10 == 0) room = power.getThermalHeadroom(10) // 1.0 là lúc máy bắt đầu tự giảm xung; hỏi dày hơn thì máy trả NaN
        second.sort()
        val mean = if (second.isEmpty()) 0.0 else second.average(); val p95 = if (second.isEmpty()) 0f else second[(second.size - 1) * 95 / 100]; val worst = second.lastOrNull() ?: 0f
        val s = Engine.sound()
        line = String.format(Locale.US, "%s  %.1f ms (p95 %.1f)%s", rate, mean, p95, if (room.isNaN()) "" else String.format(Locale.US, Look.t("  nóng %.0f%%", "  heat %.0f%%"), room * 100))
        val extra = if (stats) Engine.timings()?.joinToString(",", prefix = ",") {
            if (it < 0) "" else String.format(Locale.US, "%.3f", it)
        } ?: ",,,," else ""
        write(String.format(Locale.US, "%d,%.1f,%.2f,%.2f,%.2f,%d,%.2f,%d,%d,%.1f%s\n", (now - began) / 1000, fps, mean, p95, worst, power.currentThermalStatus, room, hinted, s?.getOrNull(0) ?: 0, (s?.getOrNull(2) ?: 0) / 48.0, extra))
        second.clear()
    }

    companion object {
        /** Tóm tắt một tệp FPS: bỏ 5 giây đầu vì lúc đó còn đang mở. */
        fun summary(f: File): String {
            val rows = f.readLines().drop(6).mapNotNull { r -> r.split(',').takeIf { it.size > 4 }?.let { Pair(it[1].toDoubleOrNull() ?: 0.0, it[3].toDoubleOrNull() ?: 0.0) } }.filter { it.first > 0 }
            if (rows.size < 5) return Look.t("${f.name}: chưa đủ 10 giây để tính", "${f.name}: need at least 10 seconds of data")
            val fps = rows.map { it.first }.sorted()
            return String.format(Locale.US, Look.t("%s%n%d giây, trung bình %.1f FPS, 5%% giây tệ nhất %.1f FPS, p95 khung %.1f ms", "%s%n%d seconds, %.1f FPS on average, 5th percentile %.1f FPS, p95 frame time %.1f ms"), f.name, rows.size, fps.average(), fps[fps.size / 20], rows.map { it.second }.average())
        }
    }
}
