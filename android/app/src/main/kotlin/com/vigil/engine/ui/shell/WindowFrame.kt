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
import android.widget.LinearLayout
import com.vigil.engine.Look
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
    c: Context, backdrop: Backdrop, private val host: WindowHost,
    private val activate: () -> Unit, private val preview: (Snap) -> Unit,
    private val save: (Box) -> Unit
) : FrameLayout(c) {
    private val col = Ui.colors(c)
    private val radius = Ui.dp(c, Dim.WINDOW_R)
    private val line = Ui.dp(c, 1)
    private val titleHeight = Ui.px(c, Dim.TITLE)
    private val reach = Ui.dp(c, Dim.LIGHT_GAP)
    private val slop = ViewConfiguration.get(c).scaledTouchSlop
    private val border = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = col.edge
        style = Paint.Style.STROKE
        strokeWidth = Ui.dp(c, .5f)
    }
    private val lights = Lights(c)
    var active = false
        set(value) {
            field = value
            elevation = Ui.dp(context, if (value) Dim.DOCK_R else Dim.CONTROL_R)
            lights.refresh()
        }
    val sheet get() = getChildAt(childCount - 1) as? Sheet
    lateinit var limits: WindowLayout
    val pose = Box()
    private val origin = Box()
    private val destination = Box()
    private val normal = Box()
    private var snapped = Snap.NONE
    // Bản chụp riêng để Dock và nền không đọc tọa độ đang kéo hoặc đang chạy lò xo.
    var committed = DesktopWindow(Box(), false)
        private set
    private var placedByUser = false
    val placement get() = if (snapped == Snap.NONE) resting else normal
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

    fun commit(box: Box, persist: Boolean = true) {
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
        if (persist) save(placement)
    }

    fun refit(layout: WindowLayout) {
        dragging = false
        limits = layout
        val normalLimits = if (placedByUser) limits else WindowLayout(limits.initialArea, 0f, 0f)
        normalLimits.fit(limits.fit(normal))
        val box = if (snapped == Snap.NONE) normalLimits.fit(resting.copy()) else limits.target(snapped, Box())
        commit(box, false)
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

    fun zoom() = snap(if (snapped == Snap.FULL) Snap.NONE else Snap.FULL)

    private fun snap(to: Snap) {
        if (snapped == Snap.NONE) normal.set(resting)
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
                    commit(start)
                    return true
                }
                val dx = rx - downX
                val dy = ry - downY
                if (!moved && (abs(dx) > slop || abs(dy) > slop)) {
                    moved = true
                    placedByUser = true
                    if (!resize && snapped != Snap.NONE) {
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
                        resize -> commit(pose)
                        !moved -> tap(ev.eventTime, rx, ry)
                        hint != Snap.NONE -> snap(hint)
                        else -> {
                            destination.set(pose)
                            destination.x = xDrag.predicted()
                            destination.y = yDrag.predicted()
                            limits.fit(destination)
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

    private inner class Lights(c: Context) : LinearLayout(c) {
        private val cell = Ui.px(c, Dim.LIGHT + Dim.LIGHT_GAP)
        private val dot = Ui.dp(c, Dim.LIGHT) / 2
        private val colors = intArrayOf(col.red, col.yellow, col.green)
        private val labels = arrayOf(Look.t("Đóng", "Close"), Look.t("Thu nhỏ", "Minimize"), Look.t("Phóng to", "Zoom"))
        private val brush = Paint(Paint.ANTI_ALIAS_FLAG)
        private var selectedIndex = -1
        private var held = false
        private var pressX = 0f
        private val hold = Runnable {
            held = true
            scaleX = 1.8f; scaleY = 1.8f
            refresh()
        }
        init {
            pivotX = 0f; pivotY = 0f
            for (i in 0..2) {
                val button = object : View(context) {
                    override fun onDraw(canvas: Canvas) {
                        val cx = width / 2f
                        val cy = height / 2f
                        val symbols = held || this@Lights.isHovered || isFocused || isPressed
                        brush.color = if (active || symbols) colors[i] else col.edge
                        brush.style = Paint.Style.FILL
                        canvas.drawCircle(cx, cy, dot, brush)
                        if (isPressed) {
                            brush.color = col.press
                            canvas.drawCircle(cx, cy, dot, brush)
                        }
                        brush.style = Paint.Style.STROKE
                        brush.strokeWidth = line
                        if (symbols) {
                            brush.color = col.text
                            val d = dot * .45f
                            when (i) {
                                0 -> {
                                    canvas.drawLine(cx - d, cy - d, cx + d, cy + d, brush)
                                    canvas.drawLine(cx + d, cy - d, cx - d, cy + d, brush)
                                }
                                1 -> canvas.drawLine(cx - d, cy, cx + d, cy, brush)
                                2 -> canvas.drawRect(cx - d, cy - d, cx + d, cy + d, brush)
                            }
                        }
                        if (isFocused && !isInTouchMode) {
                            brush.color = col.accent
                            canvas.drawCircle(cx, cy, dot + 2 * line, brush)
                        }
                    }
                    override fun drawableStateChanged() {
                        super.drawableStateChanged()
                        invalidate()
                    }
                }
                button.contentDescription = labels[i]
                button.isFocusable = true
                button.setOnClickListener {
                    activate()
                    when (i) {
                        0 -> host.close()
                        1 -> host.minimize()
                        2 -> host.zoom()
                    }
                }
                addView(button, cell, -1)
            }
        }

        fun refresh() {
            for (i in 0 until childCount) getChildAt(i).invalidate()
        }

        override fun dispatchHoverEvent(event: MotionEvent): Boolean {
            isHovered = event.actionMasked != MotionEvent.ACTION_HOVER_EXIT
            refresh()
            return super.dispatchHoverEvent(event)
        }

        override fun dispatchTouchEvent(ev: MotionEvent): Boolean {
            if (ev.actionMasked == MotionEvent.ACTION_DOWN) {
                pressX = ev.rawX
                postDelayed(hold, ViewConfiguration.getLongPressTimeout().toLong())
            }
            if (ev.actionMasked == MotionEvent.ACTION_CANCEL) {
                reset()
                return true
            }
            val next = if (ev.x >= 0 && ev.x < width && ev.y >= 0 && ev.y < height) (ev.x / cell).toInt() else -1
            if (next != selectedIndex && (!held || next < 0 || abs(ev.rawX - pressX) > slop)) {
                getChildAt(selectedIndex)?.isPressed = false
                selectedIndex = next
                getChildAt(next)?.isPressed = true
            }
            if (ev.actionMasked == MotionEvent.ACTION_UP) {
                val choice = getChildAt(selectedIndex)
                reset()
                choice?.performClick()
            }
            return true
        }

        private fun reset() {
            removeCallbacks(hold)
            getChildAt(selectedIndex)?.isPressed = false
            selectedIndex = -1
            held = false
            scaleX = 1f; scaleY = 1f
            refresh()
        }

        override fun onDetachedFromWindow() {
            reset()
            super.onDetachedFromWindow()
        }
    }
}
