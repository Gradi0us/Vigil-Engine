package com.vigil.engine.ui.shell

import android.app.ActivityManager
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.os.BatteryManager
import android.os.StatFs
import android.view.View
import com.vigil.engine.Look.t
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui
import kotlin.math.roundToInt

/** Mỗi trang đi hết một cột trước khi sang cột tiếp theo bên trái. */
internal fun desktopOrder(count: Int, columns: Int, rows: Int): List<Int> {
    val page = rows * columns
    val size = count / page * page + minOf(count % page, rows) * columns
    return List(size) { it / page * page + (columns - 1 - it % columns) * rows + it % page / columns }
}

internal class UsageRings(c: Context) : View(c) {
    private val pen = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Ui.face(c, 600)
        strokeWidth = Ui.dp(c, 4)
        strokeCap = Paint.Cap.ROUND
        textAlign = Paint.Align.CENTER
    }
    private val names = arrayOf("", "RAM", "")
    private val values = IntArray(3)
    private val numbers = Array(3) { "" }
    private val scaled = resources.configuration.fontScale * resources.displayMetrics.density
    private val caption = Type.NOTE * scaled
    private val number = Type.SECTION * scaled
    private var col = Ui.colors(c)

    fun read() {
        val c = context
        val ram = ActivityManager.MemoryInfo()
        c.getSystemService(ActivityManager::class.java).getMemoryInfo(ram)
        val disk = StatFs(c.filesDir.path)
        values[0] = c.getSystemService(BatteryManager::class.java).getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY)
        values[1] = ((1 - ram.availMem.toDouble() / ram.totalMem.coerceAtLeast(1)) * 100).roundToInt()
        values[2] = ((1 - disk.availableBytes.toDouble() / disk.totalBytes.coerceAtLeast(1)) * 100).roundToInt()
        names[0] = t("Pin", "Battery")
        names[2] = t("Ổ C", "Drive C")
        for (i in 0..2) numbers[i] = if (values[i] in 0..100) values[i].toString() else "–"
        contentDescription = names.indices.joinToString { "${names[it]} ${numbers[it]}%" }
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        val label = minOf(caption, height * .21f)
        val y = (height - label * 1.45f) / 2
        val radius = minOf(width / 7f, y - pen.strokeWidth / 2)
        if (radius <= 0) return
        for (i in 0..2) {
            val x = width * (2*i + 1) / 6f
            pen.style = Paint.Style.STROKE
            pen.color = col.fill
            canvas.drawCircle(x, y, radius, pen)
            pen.color = when (i) { 0 -> col.green; 1 -> col.accent; else -> col.yellow }
            canvas.drawArc(x-radius, y-radius, x+radius, y+radius, -90f, 3.6f * values[i].coerceIn(0,100), false, pen)
            pen.style = Paint.Style.FILL
            pen.color = col.text
            pen.textSize = minOf(number, radius * .7f)
            canvas.drawText(numbers[i], x, y - (pen.ascent() + pen.descent()) / 2, pen)
            pen.textSize = label
            canvas.drawText(names[i], x, height - pen.descent(), pen)
        }
    }

    fun theme() { col = Ui.colors(context); invalidate() }
}
