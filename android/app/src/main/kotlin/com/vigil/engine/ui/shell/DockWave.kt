package com.vigil.engine.ui.shell

import android.view.Choreographer
import android.view.HapticFeedbackConstants
import android.view.MotionEvent
import android.widget.HorizontalScrollView
import com.vigil.engine.DesktopActivity
import com.vigil.engine.ui.glass.Backdrop
import com.vigil.engine.ui.glass.GlassPane
import com.vigil.engine.ui.glass.GlassStyle
import com.vigil.engine.ui.motion.Spring
import com.vigil.engine.ui.motion.Springs
import kotlin.math.abs

/** Giữ nguyên lớp kính đã ghi khi chỉ đổi tỉ lệ. Lấy lại nền khi co xong. */
internal class DockGlass(a: DesktopActivity, behind: Backdrop) : GlassPane(a, GlassStyle.DOCK, behind) {
    override fun onPreDraw() = scaleX != 1f || super.onPreDraw()
}

internal class DockWave(
    private val host: Dock, private val glass: DockGlass, private val rail: HorizontalScrollView,
    private val cells: List<DockCell>
) : Choreographer.FrameCallback {
    private val clock = Choreographer.getInstance()
    private val track = DockTrack()
    private val amount = Spring(Springs.DOCK.response, 1f)
    private val follow = Spring(.075f, 1f)
    private val labelX = Spring(.12f, 1f)
    private val gapWidth = Spring(Springs.DOCK.response, 1f)
    private var centers = FloatArray(0)
    private var lens = DockLens(0)
    private var pitch = 1
    private var size = 1
    private var zoom = 0f
    private var calm = false
    private var over: DockCell? = null
    private var active = false
    private var posted = false
    private var last = 0L
    private var latest = 0L
    private var finger = 0f
    private var pendingScroll = 0f
    private var edge = 0f
    private var gapStart = -1
    private var gapEnd = -1

    fun layout(cell: Int, icon: Int, magnification: Float, reduce: Boolean) {
        pitch = cell
        size = icon
        zoom = magnification
        calm = reduce
        if (cells.size != centers.size) {
            centers = FloatArray(cells.size)
            lens = DockLens(cells.size)
        }
        for (i in cells.indices) lens.slots[i] = cells[i].slot
        if (active) schedule()
    }

    fun point(x: Float, time: Long, e: MotionEvent? = null) {
        if (!active) {
            active = true
            track.reset()
            if (amount.value == 0f) {
                follow.snap(x)
                labelX.snap(x)
            }
            amount.to(1f)
        }
        if (e != null) for (i in 0 until e.historySize)
            track.add(e.getHistoricalEventTime(i), e.getHistoricalX(i))
        track.add(time, x)
        latest = time
        finger = x
        schedule()
    }

    fun scroll(dx: Float) { pendingScroll += dx; schedule() }
    fun edgeScroll(x: Float) {
        edge = when {
            x < rail.left + pitch * .35f -> -pitch * 5f
            x > rail.right - pitch * .35f -> pitch * 5f
            else -> 0f
        }
        if (edge != 0f) schedule()
    }
    fun exit() {
        edge = 0f
        if (!active) return
        active = false
        amount.to(0f)
        schedule()
    }

    /** from = -1 khi thêm mới. Đích tính trên danh sách đã nhấc ô nguồn. */
    fun gap(from: Int, to: Int) {
        if (gapStart == from && gapEnd == to) return
        gapStart = from
        gapEnd = to
        val width = if (from < 0 && to >= 0) pitch.toFloat() else 0f
        if (calm) gapWidth.snap(width) else gapWidth.to(width)
        for (i in cells.indices) {
            val rank = if (from >= 0 && i > from) i - 1 else i
            val delta = if (to < 0 || i == from) 0f else
                (rank + (if (rank >= to) 1 else 0) - i) * pitch - width / 2f
            val spring = cells[i].gap
            if (calm) spring.snap(delta) else spring.to(delta)
        }
        schedule()
    }

    private fun schedule() {
        if (!posted && host.isAttachedToWindow) {
            posted = true
            clock.postFrameCallback(this)
        }
    }

    override fun doFrame(frameTimeNanos: Long) {
        posted = false
        if (centers.size != cells.size || cells.isEmpty()) { last = 0L; return }
        val dt = if (last == 0L) .008 else ((frameTimeNanos - last) * 1e-9).coerceIn(0.0, .05)
        last = frameTimeNanos
        val before = rail.scrollX
        val scroll = (pendingScroll + edge * dt).toInt()
        pendingScroll = 0f
        if (scroll != 0) rail.scrollBy(scroll, 0)
        val scrolling = edge != 0f && rail.scrollX != before
        if (scrolling) host.updateDrop()
        val sample = frameTimeNanos / 1000000 - 6
        val target = if (active && sample < latest) track.at(sample) else finger
        if (calm) {
            amount.snap(if (active) 1f else 0f)
            follow.snap(target)
            labelX.snap(target)
        } else {
            amount.advance(dt)
            follow.to(target)
            follow.advance(dt)
            labelX.to(target)
            labelX.advance(dt)
        }
        gapWidth.advance(dt)
        var next: DockCell? = null
        val x = follow.value
        for (i in cells.indices) {
            val c = cells[i]
            centers[i] = host.center(c)
            if (abs(centers[i] - x) <= c.width * .5f) next = c
        }
        val room = 2f * (glass.left - host.inset).coerceAtLeast(0)
        lens.solve(centers, x, pitch, zoom * amount.value, room, rail.left.toFloat(), rail.width.toFloat())
        glass.scaleX = 1f + minOf(room, lens.extra + gapWidth.value) / glass.width.coerceAtLeast(1)
        var moving = false
        for (i in cells.indices) {
            val c = cells[i]
            c.gap.advance(dt)
            if (c.gap.running) moving = true
            c.translationX = lens.shift[i] + c.gap.value
            c.artwork.scaleX = lens.scale[i]
            c.artwork.scaleY = lens.scale[i]
            c.dividerAfter?.translationX = c.translationX + c.slot * (lens.scale[i] - 1f) / 2
        }
        host.updateIndicators()
        if (active && next !== over && next != null && over != null)
            host.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK)
        if ((active && next != null && next !== over) || amount.value == 0f) {
            over?.caption?.alpha = 0f
            over = if (active) next else null
        }
        val label = over?.caption
        if (label != null) {
            label.translationX = (labelX.value - label.width / 2f).coerceIn(0f, maxOf(0, host.width - label.width).toFloat())
            label.translationY = -label.height - size * zoom * amount.value
            label.alpha = amount.value
        }
        if (scrolling || moving || gapWidth.running || amount.running ||
            active && (follow.running || labelX.running || sample < latest)) schedule() else last = 0L
    }

    fun stop() {
        clock.removeFrameCallback(this)
        posted = false
        last = 0L
        over?.caption?.alpha = 0f
        over = null
        active = false
        amount.snap(0f)
        gapWidth.snap(0f)
        gapStart = -1
        gapEnd = -1
        pendingScroll = 0f
        edge = 0f
        glass.scaleX = 1f
        for (i in cells.indices) {
            val c = cells[i]
            c.gap.snap(0f)
            c.translationX = 0f
            c.dividerAfter?.translationX = 0f
            c.artwork.scaleX = 1f
            c.artwork.scaleY = 1f
        }
    }
}
