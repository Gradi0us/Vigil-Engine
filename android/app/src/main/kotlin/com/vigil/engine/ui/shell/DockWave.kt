package com.vigil.engine.ui.shell

import android.graphics.RectF
import android.view.View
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

internal class DockGlass(a: DesktopActivity, behind: Backdrop) : GlassPane(a, GlassStyle.DOCK, behind) {
    private val rect = RectF()
    val halfWidth get() = rect.width() / 2f
    init { area = rect }
    fun resize(half: Float) {
        val mid = width * .5f
        if (rect.left == mid - half && rect.right == mid + half && rect.bottom == height.toFloat()) return
        rect.set(mid - half, 0f, mid + half, height.toFloat())
        invalidate()
    }
}

internal class DockDivider(a: DesktopActivity) : View(a) {
    val motion = DockMotion()
    var after = -1
}

internal class DockWave(
    private val host: Dock, private val glass: DockGlass, private val rail: HorizontalScrollView,
    private val cells: List<DockCell>, private val leaving: MutableList<DockCell>,
    private val lines: Array<DockDivider>
) : Choreographer.FrameCallback {
    private val clock = Choreographer.getInstance()
    private val track = DockTrack()
    private val amount = Spring(Springs.DOCK.response, 1f)
    private val follow = Spring(.075f, 1f)
    private val extent = DockEdge(host.resources.displayMetrics.density)
    private var initial = true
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
        if (over !in cells) { over?.caption?.alpha = 0f; over = null }
        if (calm) {
            amount.snap(if (active) 1f else 0f)
            if (gapEnd < 0) {
                gapWidth.snap(0f)
                for (i in cells.indices) cells[i].gap.snap(0f)
            }
        }
        render(0.0, true)
        initial = false
        if (active || !calm) schedule()
    }

    fun point(x: Float, time: Long, e: MotionEvent? = null) {
        if (!active) {
            active = true
            track.reset()
            if (amount.value == 0f) follow.snap(x)
            amount.to(1f)
        }
        if (e != null) for (i in 0 until e.historySize)
            track.add(e.getHistoricalEventTime(i), e.getHistoricalX(i))
        track.add(time, x)
        latest = time
        finger = x
        schedule()
    }

    fun scrolled() { if (!host.pendingLayout) schedule() }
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
        if (host.pendingLayout || centers.size != cells.size || cells.isEmpty()) { last = 0L; return }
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
        } else {
            amount.advance(dt)
            follow.to(target)
            follow.advance(dt)
        }
        gapWidth.advance(dt)
        val moving = render(dt, false)
        if (scrolling || moving || gapWidth.running || amount.running ||
            active && (follow.running || sample < latest)) schedule() else last = 0L
    }

    private fun render(dt: Double, layout: Boolean): Boolean {
        val instant = initial || calm
        var next: DockCell? = null
        val x = follow.value
        for (i in cells.indices) centers[i] = host.center(cells[i])
        val room = (host.width - 2 * host.inset - rail.width).coerceAtLeast(0).toFloat()
        lens.solve(centers, x, pitch, zoom * amount.value, room, rail.left.toFloat(), rail.width.toFloat())
        extent.move((rail.width + minOf(room, lens.extra + gapWidth.value)) * .5f, dt, instant)
        glass.resize(extent.value)
        var moving = extent.running
        for (i in cells.indices) {
            val c = cells[i]
            c.gap.advance(dt)
            val target = centers[i] + lens.shift[i] + c.gap.value
            val m = c.motion
            if (layout) m.place(target, lens.scale[i], true, instant)
            else m.advance(dt, target, lens.scale[i])
            if (c.gap.running || m.running) moving = true
            c.translationX = m.center - centers[i]
            if (!host.drop.active) c.alpha = m.amount
            c.artwork.scaleX = m.scale
            c.artwork.scaleY = m.scale
            host.anchors.track(c, active && m.amount == 1f)
            if (abs(m.center - x) <= c.width * .5f * m.scale) next = c
        }
        for (line in lines) {
            val i = line.after
            val base = host.center(line)
            val shift = if (i < 0) 0f else lens.shift[i] + cells[i].gap.value +
                cells[i].slot * (lens.scale[i] - 1f) * .5f
            val m = line.motion
            if (layout) m.place(base + shift, 1f, i >= 0, instant)
            else m.advance(dt, base + shift, 1f)
            line.translationX = m.center - base
            line.alpha = m.amount
            if (m.running) moving = true
        }
        for (i in leaving.lastIndex downTo 0) {
            val c = leaving[i]
            val m = c.motion
            val base = host.center(c)
            if (layout) m.place(base, 1f, false, instant) else m.advance(dt, base, 1f)
            c.translationX = m.center - base
            c.artwork.scaleX = m.scale
            c.artwork.scaleY = m.scale
            c.alpha = m.amount
            if (m.running) moving = true
            else if (!layout) host.discard(leaving.removeAt(i))
        }
        host.updateIndicators()
        if (!layout && active && next !== over && next != null && over != null)
            host.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK)
        if ((active && next != null && next !== over) || amount.value == 0f) {
            over?.caption?.alpha = 0f
            over = if (active) next else null
        }
        val focused = over
        if (focused != null) {
            val label = focused.caption
            label.translationX = (focused.motion.center - label.width / 2f).coerceIn(0f, maxOf(0, host.width - label.width).toFloat())
            label.translationY = -label.height - size * zoom * amount.value
            label.alpha = amount.value
        }
        return moving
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
        initial = true
        for (i in cells.indices) {
            val c = cells[i]
            c.gap.snap(0f)
            c.translationX = 0f
            c.artwork.scaleX = 1f
            c.artwork.scaleY = 1f
        }
    }
}
