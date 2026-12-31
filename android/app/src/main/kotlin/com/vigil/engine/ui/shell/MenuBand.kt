package com.vigil.engine.ui.shell

import android.content.Context
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Shader
import android.view.View
import android.view.ViewGroup
import android.widget.Space
import com.vigil.engine.ui.glass.AdaptiveInk
import com.vigil.engine.ui.glass.Contrast
import com.vigil.engine.ui.glass.GlassSamples
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui
import kotlin.math.abs

/** Cả thanh dùng một màu mực; lớp phủ đậm nhạt theo nền dưới từng mục. */
internal class MenuBand(
    c: Context, private val rail: ViewGroup, private val applyInk: (View, Int) -> Unit
) : View(c) {
    private val wash = Paint()
    private var data: GlassSamples? = null
    private var layoutKey = -1

    fun reset() { layoutKey = -1 }

    fun update(samples: GlassSamples) {
        data = samples
        reset()
        arrange()
    }

    fun arrange() {
        val samples = data ?: return
        if (width <= 0) return
        var key = width
        for (i in 0 until rail.childCount) {
            val child = rail.getChildAt(i)
            key = ((key * 31 + child.left) * 31 + child.right) * 31 + child.visibility
        }
        if (key == layoutKey) return
        layoutKey = key
        val n = samples.columns
        fun mean(x: Int) = samples.region(x, x + n / 4).sumOf(Contrast::luminance) / (samples.rows * (n / 4))
        val minimum = if (abs(mean(0) - mean(n - n / 4)) > .16) 12 else 0
        // Trắng trừ khi phần lớn nền sáng hẳn, như macOS.
        val all = samples.region(0, n, 1, samples.rows - 1)
        val ink0 = if (all.count { Contrast.luminance(it) > .4 } * 2 > all.size) Ui.BLACK else Ui.WHITE
        val stops = ArrayList<Float>()
        val colors = ArrayList<Int>()
        val order = if (rail.layoutDirection == LAYOUT_DIRECTION_RTL)
            rail.childCount - 1 downTo 0 else 0 until rail.childCount
        for (i in order) {
            val item = rail.getChildAt(i)
            if (item is Space || item.visibility != VISIBLE || item.width == 0) continue
            val pad = minOf(item.width / 4, Ui.px(context, Dim.GAP))
            val left = ((item.left + pad).toFloat() / width).coerceIn(0f, 1f)
            val right = ((item.right - pad).toFloat() / width).coerceIn(0f, 1f)
            if (left >= right) continue
            val start = (left * n).toInt()
            val end = minOf(n, (right * n).toInt() + 1)
            val ink = AdaptiveInk.choose(samples.region(start, end, 1, samples.rows - 1), minimum, fixed = ink0)
            applyInk(item, ink.foreground)
            stops.add(left)
            stops.add(right)
            colors.add(ink.overlay)
            colors.add(ink.overlay)
        }
        wash.shader = if (colors.isEmpty()) null else LinearGradient(0f, 0f, width.toFloat(), 0f,
            colors.toIntArray(), stops.toFloatArray(), Shader.TileMode.CLAMP)
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        if (wash.shader != null) canvas.drawRect(0f, 0f, width.toFloat(), height.toFloat(), wash)
    }
}
