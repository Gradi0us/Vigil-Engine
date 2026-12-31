package com.vigil.engine.ui.shell

import android.content.Context
import android.graphics.Canvas
import android.graphics.Outline
import android.graphics.Paint
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.view.ViewOutlineProvider
import android.widget.FrameLayout
import com.vigil.engine.ui.glass.Backdrop
import com.vigil.engine.ui.glass.GlassPane
import com.vigil.engine.ui.glass.GlassStyle
import com.vigil.engine.ui.kit.Sheet
import com.vigil.engine.ui.motion.DragTracker
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui
import kotlin.math.abs
import kotlin.math.roundToInt

internal class WindowFrame(
    c: Context, backdrop: Backdrop, host: WindowHost,
    private val activate: () -> Unit, private val preview: (Snap) -> Unit,
    private val placement: WindowPlacement, private val save: (Box) -> Unit,
    private val placed: () -> Unit
) : FrameLayout(c) {
    private var col = Ui.colors(c)
    private val radius = Ui.dp(c, Dim.WINDOW_R)
    private val titleHeight = Ui.px(c, Dim.TITLE)
    private val reach = Ui.dp(c, Dim.LIGHT_GAP)
    private val slop = ViewConfiguration.get(c).scaledTouchSlop
    private val border = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = col.edge
        style = Paint.Style.STROKE
        strokeWidth = Ui.dp(c, .5f)
    }
    private val lights = WindowLights(c, host, activate)
    var active = false
        set(value) {
            field = value
            elevation = Ui.dp(context, if (value) Dim.DOCK_R else Dim.CONTROL_R)
            lights.front = value
        }
    val sheet get() = getChildAt(childCount - 1) as? Sheet
    lateinit var limits: WindowLayout
    val pose = Box()
    private val origin = Box()
    private val destination = Box()
    private var startSnap = Snap.NONE
    private var snapped = Snap.NONE
    // Bản chụp riêng để Dock và nền không đọc tọa độ đang kéo hoặc đang chạy lò xo.
    var committed = DesktopWindow(Box(), false)
        private set
    private val zoom = Motion(this, Springs.ZOOM) { interpolate(it) }
    private val opening = Motion(this, Springs.WINDOW_OPEN) { interpolate(it) }
    private val closing = Motion(this, Springs.WINDOW_CLOSE) { interpolate(it) }
    private val glide = Motion(this, Springs.MOVE) { interpolate(it) }
    val resting get() = if (opening.running || zoom.running || glide.running) destination else pose
    private val xDrag = DragTracker()
    private val yDrag = DragTracker()
    private val start = Box()
    private var horizontal = 0
    private var vertical = 0
    private var downX = 0f
    private var downY = 0f
    private var moved = false
    private var lastTap = -1L
    private var tapX = 0f
    private var tapY = 0f
    private var hint = Snap.NONE
    private val settled: () -> Unit = { commit(destination) }

    init {
        pivotX = 0f
        pivotY = 0f
        clipChildren = false
        clipToPadding = false
        clipToOutline = true
        outlineAmbientShadowColor = col.scrim
        outlineSpotShadowColor = col.scrim
        outlineProvider = object : ViewOutlineProvider() {
            override fun getOutline(v: View, outline: Outline) {
                outline.setRoundRect(0, 0, width, height, radius)
            }
        }
        setBackgroundColor(col.window)
        addView(GlassPane(c, GlassStyle.SIDEBAR, backdrop), Ui.px(c, Dim.SIDEBAR), -1)
        addView(lights, LayoutParams(-2, Ui.px(c, Dim.HIT)).apply {
            leftMargin = Ui.px(c, Dim.ROW_PAD)
            topMargin = (titleHeight - height) / 2
        })
    }

    fun restyle() {
        col = Ui.colors(context)
        setBackgroundColor(col.window)
        border.color = col.edge
        outlineAmbientShadowColor = col.scrim
        outlineSpotShadowColor = col.scrim
        lights.restyle()
    }

    fun install(content: View) = addView(content, 1, LayoutParams(-1, -1))

    override fun dispatchDraw(canvas: Canvas) {
        super.dispatchDraw(canvas)
        val d = border.strokeWidth / 2
        canvas.drawRoundRect(d, d, width - d, height - d, radius - d, radius - d, border)
    }

    private fun display() {
        x = pose.x
        y = pose.y
        scaleX = if (width > 0) pose.w / width else 1f
        scaleY = if (height > 0) pose.h / height else 1f
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        display()
    }

    fun stop() { zoom.stop(); glide.stop(); opening.stop(); closing.stop() }

    fun commit(box: Box) {
        stop()
        limits.fit(pose.set(box))
        val params = layoutParams
        val w = pose.w.roundToInt()
        val h = pose.h.roundToInt()
        if (params.width != w || params.height != h) {
            params.width = w
            params.height = h
            requestLayout()
        }
        display()
        committed = DesktopWindow(pose.copy(), snapped == Snap.FULL)
        placed()
    }

    fun refit(layout: WindowLayout) {
        dragging = false
        limits = layout
        commit(if (snapped == Snap.NONE) placement.normal(layout) else layout.target(snapped, Box()))
    }

    fun animateFrom(box: Box, to: Box = pose) {
        destination.set(to)
        pose.set(box)
        fly(opening)
    }

    fun transform(a: Box, b: Box, t: Float) {
        pose.mix(a, b, t.coerceIn(0f, 1f))
        display()
    }

    fun contract() {
        stop()
        origin.set(pose)
        destination.set(pose.x + pose.w * .02f, pose.y + pose.h * .02f, pose.w * .96f, pose.h * .96f)
        closing.snap(0f)
        closing.to(1f)
    }

    private fun interpolate(t: Float) = transform(origin, destination, t)

    private fun fly(motion: Motion, velocity: Float = 0f) {
        stop()
        origin.set(pose)
        motion.snap(0f)
        motion.to(1f, velocity, settled)
    }

    fun zoom(user: Boolean = true) = snap(if (snapped == Snap.FULL) Snap.NONE else Snap.FULL, user)

    private fun snap(to: Snap, user: Boolean = true, fromDrag: Boolean = false) {
        val normal = placement.normal(limits)
        if (user) {
            // Lưu khung để khôi phục, không ghi đè cỡ gốc bằng cỡ đã ép theo lề.
            val box = if (fromDrag) pose else normal
            save(placement.change(box, false, false, move = fromDrag))
        }
        if (to == Snap.NONE) destination.set(normal) else limits.target(to, destination)
        snapped = to
        fly(zoom)
    }

    // Nhường nút và ô nhập trên thanh công cụ cho nội dung.
    override fun dispatchTouchEvent(ev: MotionEvent): Boolean {
        if (ev.actionMasked == MotionEvent.ACTION_DOWN) activate()
        return super.dispatchTouchEvent(ev)
    }

    override fun onInterceptTouchEvent(ev: MotionEvent): Boolean {
        if (ev.actionMasked != MotionEvent.ACTION_DOWN) return false
        horizontal = 0
        vertical = 0
        if (sheet != null || ev.x >= lights.left && ev.x < lights.right && ev.y < titleHeight) return false
        val corner = reach * 2
        val nearX = ev.x < corner || ev.x >= width - corner
        val nearY = ev.y < corner || ev.y >= height - corner
        val rx = if (nearY) corner else reach
        val ry = if (nearX) corner else reach
        horizontal = if (ev.x < rx) -1 else if (ev.x >= width - rx) 1 else 0
        vertical = if (ev.y < ry) -1 else if (ev.y >= height - ry) 1 else 0
        return horizontal != 0 || vertical != 0
    }

    override fun onTouchEvent(ev: MotionEvent): Boolean {
        val rx = ev.rawX
        val ry = ev.rawY
        val resize = horizontal != 0 || vertical != 0
        when (ev.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                dragging = false
                if (!resize && ev.y > titleHeight) return true
                stop()
                start.set(pose)
                startSnap = snapped
                initialX = ev.x * scaleX
                initialY = ev.y * scaleY
                downX = rx; downY = ry
                xDrag.down(rx, pose.x, ev.eventTime)
                yDrag.down(ry, pose.y, ev.eventTime)
                moved = false
                hint = Snap.NONE
                dragging = true
            }
            MotionEvent.ACTION_MOVE, MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                if (!dragging) return true
                if (ev.actionMasked == MotionEvent.ACTION_CANCEL) {
                    preview(Snap.NONE)
                    dragging = false
                    snapped = startSnap
                    commit(start)
                    return true
                }
                val dx = rx - downX
                val dy = ry - downY
                if (!moved && (abs(dx) > slop || abs(dy) > slop)) {
                    moved = true
                    if (!resize && snapped != Snap.NONE) {
                        val normal = placement.normal(limits)
                        val left = start.x + initialX * (1 - normal.w / start.w)
                        pose.set(left, start.y, normal.w, normal.h)
                        xDrag.down(downX, left, ev.downTime)
                    }
                }
                if (moved) {
                    lastTap = -1
                    snapped = Snap.NONE
                    if (resize) limits.resize(start, horizontal, vertical, dx, dy, pose)
                    else {
                        pose.x = xDrag.move(rx, ev.eventTime)
                        pose.y = yDrag.move(ry, ev.eventTime)
                        limits.fit(pose)
                        val next = limits.edge(start.x + initialX + dx, start.y + initialY + dy, reach)
                        if (next != hint) preview(next)
                        hint = next
                    }
                    display()
                }
                if (ev.actionMasked == MotionEvent.ACTION_UP) {
                    dragging = false
                    preview(Snap.NONE)
                    when {
                        resize && moved -> {
                            save(placement.change(pose, horizontal != 0, vertical != 0))
                            commit(pose)
                        }
                        resize -> commit(start)
                        !moved -> tap(ev.eventTime, rx, ry)
                        hint != Snap.NONE -> snap(hint, fromDrag = true)
                        else -> {
                            destination.set(pose)
                            destination.x = xDrag.predicted()
                            destination.y = yDrag.predicted()
                            limits.fit(destination)
                            save(placement.change(destination, false, false))
                            fly(glide, 1f / .18f)
                        }
                    }
                }
            }
        }
        return true
    }

    private var dragging = false
    private var initialX = 0f
    private var initialY = 0f

    private fun tap(time: Long, rx: Float, ry: Float) {
        if (lastTap >= 0 && time - lastTap <= ViewConfiguration.getDoubleTapTimeout() &&
            abs(rx - tapX) <= slop * 3 && abs(ry - tapY) <= slop * 3) {
            lastTap = -1
            zoom()
        } else {
            lastTap = time
            tapX = rx; tapY = ry
            commit(pose)
        }
    }
}
