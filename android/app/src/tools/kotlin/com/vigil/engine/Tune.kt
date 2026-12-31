package com.vigil.engine

import android.content.Context
import java.io.File
import java.util.Locale

/** Đo từng công tắc của toi_uu.h ngay trên máy: cùng chương trình, tắt rồi bật, nhiều lượt xen kẽ, lấy số giữa. */
object Tune {
    class Sample(val name: String, val args: List<String>)
    private val samples = listOf(Sample("khoi", listOf("120")), Sample("toan", emptyList()), Sample("threads", emptyList()), Sample("files", emptyList()),
        Sample("d3d9cube", listOf("240")), Sample("d3d11cube", listOf("240")), Sample("d3d11luong", listOf("120")), Sample("d3d12cube", listOf("240")))
    private class Cell { val ms = ArrayList<Double>(); val fps = ArrayList<Double>(); val cpu = ArrayList<Double>(); var bad = 0; var table = "" }
    private val FRAME = Regex("([0-9.]+) FPS")
    private val WORK = Regex("CPU mỗi khung ([0-9.]+) ms")
    private fun mid(v: List<Double>): Double = if (v.isEmpty()) Double.NaN else v.sorted().let { if (it.size % 2 == 1) it[it.size / 2] else (it[it.size / 2 - 1] + it[it.size / 2]) / 2 }
    private fun show(v: Double) = if (v.isNaN()) "-" else String.format(Locale.US, "%.2f", v)

    /** each: đo thêm từng công tắc một, lật ngược so với mặc định. */
    fun run(c: Context, each: Boolean, rounds: Int, stopped: () -> Boolean, say: (String) -> Unit): File {
        val dir = SelfTest.unpack(c); val opts = Engine.optList()
        val defaults = Look.t("mặc định", "Default")
        val allOff = Look.t("tắt hết", "All off")
        val cases = LinkedHashMap<String, String>()
        cases[allOff] = "tat"; cases[defaults] = opts.joinToString(";") { "${it.name}=${if (it.def) 1 else 0}" }; cases[Look.t("hiệu năng cao", "High performance")] = cases[defaults] + ";cao"
        Store.optString(c).takeIf { it.isNotEmpty() }?.let { cases[Look.t("bạn chọn", "Custom")] = cases[defaults] + ";" + it }
        if (each) for (o in opts) cases[(if (o.def) Look.t("tắt riêng ", "Disable ") else Look.t("bật riêng ", "Enable ")) + o.name] = cases[defaults] + ";" + o.name + "=" + (if (o.def) 0 else 1)
        val b = StringBuilder(SelfTest.device(c)); val csv = StringBuilder("chuong_trinh,cau_hinh,luot,ma,ms,fps,cpu_ms_moi_khung\n")
        val stamp = Store.stamp(); val file = File(Store.results(c), "toi-uu-$stamp.txt"); val raw = File(Store.results(c), "toi-uu-$stamp.csv")
        b.append(Look.t("Mỗi ô là số giữa của $rounds lượt. ms: cả lần chạy, tính cả lúc mở. Các lượt chạy xen kẽ để máy nóng lên không làm lệch một phía.\n", "Each value is the median of $rounds runs. Times in ms include startup. Runs alternate to reduce the effect of heat.\n"))
        for (s in samples) {
            val exe = File(dir, s.name + ".exe")
            if (!exe.isFile || stopped()) continue
            val cells = cases.keys.associateWith { Cell() }
            for (round in 1..rounds) for ((name, opt) in cases) {
                if (stopped()) break
                say(Look.t("$b\n${s.name}: lượt $round/$rounds, $name", "$b\n${s.name}: run $round/$rounds, $name"))
                val r = Runner.exe(c, exe, s.args, mapOf("VIGIL_OPT" to opt, "VIGIL_STATS" to "1"), 180)
                val cell = cells.getValue(name)
                val fps = FRAME.find(r.err)?.groupValues?.get(1)?.toDoubleOrNull(); val cpu = WORK.find(r.err)?.groupValues?.get(1)?.toDoubleOrNull()
                if (r.ok) { cell.ms.add(r.ms.toDouble()); fps?.let { cell.fps.add(it) }; cpu?.let { cell.cpu.add(it) } } else cell.bad++
                if (r.err.contains("công tắc")) cell.table = r.err.substring(r.err.lastIndexOf("công tắc"))
                csv.append("${s.name},$name,$round,${r.code},${r.ms},${fps ?: ""},${cpu ?: ""}\n")
            }
            val off = mid(cells.getValue(allOff).ms)
            b.append("\n== ").append(s.name).append('\n').append(String.format(Locale.US, "%-26s %10s %8s %9s %12s%n", Look.t("cấu hình", "Settings"), "ms", Look.t("so tắt", "vs off"), "FPS", Look.t("CPU/khung", "CPU/frame")))
            for ((name, cell) in cells) {
                val ms = mid(cell.ms)
                b.append(String.format(Locale.US, "%-26s %10s %8s %9s %12s%s%n", name, show(ms), if (ms.isNaN() || off.isNaN()) "-" else String.format(Locale.US, "%+.1f%%", (ms / off - 1) * 100), show(mid(cell.fps)), show(mid(cell.cpu)), if (cell.bad > 0) Look.t("  HỎNG ${cell.bad} lượt", "  Failed runs: ${cell.bad}") else ""))
            }
            cells.getValue(defaults).table.takeIf { it.isNotEmpty() }?.let { b.append(Look.t("-- số lần dùng, cấu hình mặc định\n", "-- Usage counts with default settings\n")).append(EngineText.report(it.trimEnd())).append('\n') }
            file.writeText(b.toString()); raw.writeText(csv.toString())
        }
        if (stopped()) b.append(Look.t("\n(dừng giữa chừng)\n", "\n(stopped early)\n"))
        file.writeText(b.toString()); raw.writeText(csv.toString())
        say(Look.t("$b\nĐã ghi: ${file.path}", "$b\nSaved to ${file.path}"))
        return file
    }
}
