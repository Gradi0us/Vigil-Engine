package com.vigil.engine

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Typeface
import android.view.View
import java.util.Locale

internal fun batteryDegrees(tenths: Int?): Double? = tenths?.takeIf { it in -400..1000 }?.div(10.0)

// Android reports a discrete thermal status, not the SoC temperature in °C.
internal class HeatTrace(private val capacity: Int = 60) {
    private val data = IntArray(capacity)
    private var head = 0
    var size = 0
        private set
    fun record(level: Int?) {
        data[head] = level?.takeIf { it in 0..6 } ?: -1
        head = (head + 1) % capacity
        if (size < capacity) size++
    }
    operator fun get(i: Int) = data[(head + capacity - size + i) % capacity]
}

internal data class MetricRow(val label: String, val value: String, val unit: String,
                              val second: String = "", val suffix: String = "", val fg: Boolean = false, val api: String = "",
                              val thermal: Int? = null)

internal fun metricRows(full: Boolean, load: Double, cores: Long, clocks: String, busy: Int?,
                        allocated: Long?, rss: Long?, swap: Long?, fps: Double, output: Double?, apiId: Int? = null,
                        thermal: Int? = null, batteryC: Double? = null) = buildList {
    fun memory(n: Long?, divisor: Long): String? = n?.takeIf { it >= 0 }?.let {
        if (it in 1 until divisor) "<1" else (it / divisor).toString()
    }
    fun pair(label: String, first: String?, unit: String, second: String?, suffix: String) {
        if (first != null) add(MetricRow(label, first, unit, second.orEmpty(), suffix))
        else if (second != null) add(MetricRow(label, second, suffix))
    }
    if (full) {
        val peak = clocks.split(' ').mapNotNull { it.substringAfter(':').toIntOrNull() }.filter { it > 0 }.maxOrNull()
        val cpu = if (cores > 0 && load.isFinite() && load >= 0)
            Math.round(load / cores).coerceAtMost(100).toString() else null
        pair("CPU", cpu, "%", peak?.toString(), "MHz")
        pair("GPU", busy?.takeIf { it in 0..100 }?.toString(), "%",
            memory(allocated, 1048576), "VRAM MiB")
        pair("RAM", memory(rss, 1024), "MiB", memory(swap, 1024), "SWAP MiB")
        val level = thermal?.takeIf { it in 0..6 }
        val temp = batteryC?.takeIf { it in -40.0..100.0 }
        if (temp != null) add(MetricRow("BAT", String.format(Locale.US, "%.1f", temp), "°C", thermal = level))
        else if (level != null) add(MetricRow("OS", "$level/6", "", thermal = level))
    }
    val fg = output != null && output > 0 && output.isFinite()
    val rate = if (fg) output!! else fps
    val api = when (apiId) {
        1 -> "DDraw"
        2 -> "OpenGL"
        3 -> "Vulkan"
        9 -> "D3D9"
        11 -> "D3D11"
        12 -> "D3D12"
        else -> ""
    }
    if (rate.isFinite() && rate >= 0) add(MetricRow("FPS", Math.round(rate).toString(), "", fg = fg, api = api))
}

internal class MetricOverlay(context: Context) : View(context) {
    private val ink = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Typeface.create("sans-serif-condensed", Typeface.BOLD)
        setShadowLayer(1.4f, 1f, 1f, 0xff000000.toInt())
    }
    private var rows = emptyList<MetricRow>()
    private val heat = HeatTrace()
    private val density = resources.displayMetrics.density
    private val wide get() = rows.any { it.label != "FPS" }

    private val span get() = if (wide) 230f else if (rows.lastOrNull()?.api.isNullOrEmpty()) 101f else 171f

    fun update(next: List<MetricRow>) {
        val level = next.firstNotNullOfOrNull { it.thermal }
        heat.record(level)
        if (rows == next && level == null) return
        val resize = rows.lastOrNull()?.api != next.lastOrNull()?.api || rows.size != next.size || wide != next.any { it.label != "FPS" } ||
            rows.lastOrNull()?.fg != next.lastOrNull()?.fg
        rows = next
        if (resize) requestLayout()
        invalidate()
    }

    override fun onMeasure(w: Int, h: Int) {

        val scale = minOf(density, MeasureSpec.getSize(w) * .56f / span,
            MeasureSpec.getSize(h) * .45f / (rows.size * 20 + 6 + (if (rows.lastOrNull()?.fg == true) 11 else 0)))
        setMeasuredDimension((span * scale).toInt(), ((rows.size * 20 + 6 + (if (rows.lastOrNull()?.fg == true) 11 else 0)) * scale).toInt())
    }

    private fun Canvas.field(x: Float, y: Float, value: String, unit: String) {
        ink.textAlign = Paint.Align.RIGHT
        ink.textSize = 19f
        ink.textScaleX = .9f
        val length = ink.measureText(value)
        if (length > 48f) ink.textScaleX *= 48f / length
        drawText(value, x, y, ink)
        ink.textAlign = Paint.Align.LEFT
        ink.textScaleX = 1f
        ink.textSize = 10f
        drawText(unit, x + 4f, y - 6f, ink)
    }

    private fun warm(level: Int) = when (level) {
        0 -> 0xff5ee6be.toInt()
        1 -> 0xffffd066.toInt()
        2 -> 0xffff9833.toInt()
        else -> 0xffff6262.toInt()
    }

    private fun drawHeat(canvas: Canvas, row: MetricRow, level: Int, y: Float) {
        // Right edge = latest sample. Missing samples leave a gap.
        val end = if (row.label == "OS") 220f else 169f
        val step = (end - 118f) / 60f
        for (i in 0 until heat.size) {
            val sample = heat[i]
            if (sample < 0) continue
            ink.color = warm(sample)
            val x = end - (heat.size - i) * step
            canvas.drawRect(x, y - 2f - sample * 2f, x + step, y, ink)
        }
        if (row.label != "OS") {
            ink.textSize = 14f
            ink.textAlign = Paint.Align.RIGHT
            ink.color = warm(level)
            canvas.drawText("OS $level/6", 225f, y, ink)
        }
    }

    override fun onDraw(canvas: Canvas) {
        if (rows.isEmpty()) return
        canvas.drawColor(0x82090000.toInt())
        val scale = width / span
        canvas.save()
        canvas.scale(scale, scale)
        rows.forEachIndexed { index, row ->
            var y = 19f + index * 20f
            if (row.fg) {
                ink.textAlign = Paint.Align.LEFT
                ink.textScaleX = 1f
                ink.textSize = 10f
                ink.color = 0xff65edd1.toInt()
                canvas.drawText("FRAME GEN", 5f, y - 6f, ink)
                y += 11f
            }
            ink.textSize = 18f
            ink.textScaleX = .9f
            ink.textAlign = Paint.Align.LEFT
            ink.color = when (row.label) {
                "GPU" -> 0xff16b477.toInt()
                "CPU", "RAM" -> 0xff22a8ee.toInt()
                "BAT", "OS" -> 0xffffcf72.toInt()
                else -> 0xffdfaaaa.toInt()
            }
            canvas.drawText(if (row.label == "BAT" && Look.vi()) "PIN" else row.label, 5f, y, ink)
            ink.color = if (row.label == "FPS") -1 else 0xffff920d.toInt()
            canvas.field(94f, y, row.value, row.unit)
            row.thermal?.let { drawHeat(canvas, row, it, y) }
            if (row.api.isNotEmpty()) {
                ink.color = 0xffff5252.toInt()
                ink.textSize = 17f
                canvas.drawText(row.api, 105f, y, ink)
            }
            if (row.second.isNotEmpty()) canvas.field(173f, y, row.second, row.suffix)
        }
        canvas.restore()
    }
}
