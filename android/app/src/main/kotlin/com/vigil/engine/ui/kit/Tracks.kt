package com.vigil.engine.ui.kit

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.os.Bundle
import android.view.HapticFeedbackConstants
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.view.accessibility.AccessibilityEvent
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.FrameLayout
import com.vigil.engine.Look
import com.vigil.engine.ui.glass.BackdropSource
import com.vigil.engine.ui.glass.GlassPane
import com.vigil.engine.ui.glass.GlassStyle
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui
import kotlin.math.abs
import kotlin.math.roundToInt

abstract class Track internal constructor(c: Context, private val binary: Boolean) : FrameLayout(c) {
    private val col = Ui.colors(c)
    private val d = resources.displayMetrics.density
    private val p = Paint(Paint.ANTI_ALIAS_FLAG)
    private var pos = 0f
    private var stretch = 0f
    private var held = 0f
    private val startX get() = if (binary) width / 2f - Dim.GAP*d else minOf(Dim.SLIDER_END*d, width / 2f)
    private val travel get() = width - startX * 2
    private val rail = object : View(c) {
        override fun onDraw(canvas: Canvas) {
            val r = (if (binary) Dim.SIDE_ICON / 2 else Dim.STROKE) * d
            val l = if (binary) width / 2f - Dim.HIT*d / 2 else startX - r
            val y = height / 2f
            p.color = col.select
            canvas.drawRoundRect(l, y-r, width-l, y+r, r, r, p)
            p.color = col.accent
            if (binary) p.alpha = (255 * fraction(pos)).toInt()
            canvas.drawRoundRect(l, y-r, if (binary) width-l else startX + travel*pos + r, y+r, r, r, p)
            if (!binary && divisions in 2..30) {
                p.color = col.text2
                for (i in 1 until divisions) canvas.drawCircle(startX + travel*i/divisions, y, d, p)
            }
        }
    }
    private val source = BackdropSource(c)
    private val knob = object : GlassPane(c, GlassStyle.KNOB, source) {
        override fun onDraw(canvas: Canvas) {
            if (held > 0f) super.onDraw(canvas)
            p.color = col.onAccent
            p.alpha = (255 - 175 * held).toInt()
            canvas.drawCircle(width / 2f, height / 2f, width / 2f, p)
            p.style = Paint.Style.STROKE
            p.strokeWidth = d
            p.color = col.edge
            canvas.drawCircle(width / 2f, height / 2f, (width-d)/2, p)
            p.style = Paint.Style.FILL
        }
    }
    private val position = Move(this) { pos = it; place(); rail.invalidate() }
    private val growth = Move(knob) { held = fraction(it); knob.press = held; place(); knob.invalidate() }
    private val strain = Move(knob, .18f, .95f) { stretch = it; place() }
    private val slop = ViewConfiguration.get(c).scaledTouchSlop
    private var pointer = -1
    private var down = 0f
    private var downY = 0f
    private var lastX = 0f
    private var lastTime = 0L
    private var speed = 0f
    private var initial = 0f
    private var origin = 0f
    private var dragging = false
    private var tick = 0
    protected var divisions = if (binary) 1 else 0
    protected var amount = 0f
        private set

    init {
        interactive(if (binary) Look.t("Công tắc", "Switch") else Look.t("Mức", "Level"))
        accessibilityDelegate = null
        minimumWidth = px(if (binary) Dim.HIT else Dim.SIDEBAR)
        source.addView(rail, MATCH, MATCH)
        source.importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS
        knob.importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
        addView(source, MATCH, MATCH)
        addView(knob, px(Dim.KNOB), px(Dim.KNOB))
        clipChildren = false
    }
    override fun onMeasure(w: Int, h: Int) {
        super.onMeasure(MeasureSpec.makeMeasureSpec(resolveSize(minimumWidth, w), MeasureSpec.EXACTLY),
            MeasureSpec.makeMeasureSpec(resolveSize(minimumHeight, h), MeasureSpec.EXACTLY))
    }
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        super.onLayout(changed, l, t, r, b)
        place()
    }
    private fun place() {
        knob.translationX = startX + pos * travel - knob.width / 2f
        knob.translationY = (height - knob.height) / 2f
        knob.scaleX = 1 + held * (.36f + stretch)
        knob.scaleY = 1 + held * (.32f - stretch * .55f)
    }
    protected abstract fun changed(v: Float)
    protected open fun done() = Unit
    protected fun assign(x: Float, user: Boolean = false, follow: Boolean = false, velocity: Float = Float.NaN) {
        val next = quantize(x, divisions)
        if (!follow && pointer == -1 && (pos != next || amount != next)) position.to(next, velocity)
        if (next == amount) return
        amount = next
        if (user) changed(next)
    }
    private fun commit(x: Float) {
        if (amount != quantize(x, divisions)) performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK)
        assign(x, true)
        done()
        sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_SELECTED)
    }
    private fun update(e: MotionEvent, i: Int) {
        val x = e.getX(i)
        if (!dragging && abs(x - down) > slop) {
            dragging = true
            parent?.requestDisallowInterceptTouchEvent(true)
        }
        if (!dragging && binary) return
        val dt = e.eventTime - lastTime
        if (dt > 0 && (x != lastX || dt > 40)) speed = (x-lastX) / dt
        lastTime = e.eventTime
        lastX = x
        if (!strain.calm && speed != 0f) {
            strain.snap(minOf(.23f, abs(speed) / d * .16f))
            strain.to(0f)
        }
        val f = dragPosition(x, down, origin, travel)
        position.snap(f)
        val index = (f * if (divisions > 0) divisions else 10).roundToInt()
        if (tick != index) performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK)
        tick = index
        if (!binary) assign(f, true, true)
    }
    private fun release(cancel: Boolean) {
        if (pointer == -1) return
        pointer = -1
        parent?.requestDisallowInterceptTouchEvent(false)
        isPressed = false
        growth.to(0f)
        if (cancel) assign(initial, true)
        else if (binary && !dragging) performClick()
        else {
            val kick = (speed * 1000f / travel.coerceAtLeast(1f)).coerceIn(-3f, 3f)
            assign(pos, true, velocity = kick)
            done()
            sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_SELECTED)
        }
    }
    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (!isEnabled) return false
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                pointer = event.getPointerId(0)
                down = event.x
                downY = event.y
                lastX = down
                lastTime = event.eventTime
                speed = 0f
                initial = amount
                tick = (initial * if (divisions > 0) divisions else 10).roundToInt()
                dragging = false
                isPressed = true
                position.snap(pos)
                growth.to(1f)
                origin = if (binary || abs(down - startX - pos*travel) <= (Dim.KNOB / 2 + Dim.FOCUS)*d) pos
                    else dragPosition(down, startX, 0f, travel)
                update(event, 0)
            }
            MotionEvent.ACTION_MOVE, MotionEvent.ACTION_UP -> {
                if (pointer == -1) return true
                val i = event.findPointerIndex(pointer)
                if (i < 0 || abs(event.getY(i) - downY) > height) release(true)
                else {
                    if (!binary && !dragging && event.actionMasked == MotionEvent.ACTION_UP &&
                        abs(event.getX(i) - down) <= slop) {
                        origin = dragPosition(down, startX, 0f, travel)
                    }
                    update(event, i)
                    if (event.actionMasked == MotionEvent.ACTION_UP) release(false)
                }
            }
            MotionEvent.ACTION_POINTER_UP -> if (event.getPointerId(event.actionIndex) == pointer) release(true)
            MotionEvent.ACTION_CANCEL -> release(true)
        }
        return true
    }
    override fun performClick(): Boolean {
        if (!isEnabled) return false
        commit(if (binary) 1f - amount else amount)
        super.performClick()
        return true
    }
    private fun adjust(direction: Int): Boolean {
        if (!isEnabled) return false
        commit(amount + direction / (if (divisions > 0) divisions else 20).toFloat())
        return true
    }
    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean = when (keyCode) {
        KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_DOWN -> adjust(-1)
        KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_DPAD_UP -> adjust(1)
        KeyEvent.KEYCODE_ESCAPE -> if (pointer >= 0) { release(true); true } else super.onKeyDown(keyCode, event)
        else -> super.onKeyDown(keyCode, event)
    }
    override fun onInitializeAccessibilityNodeInfo(info: AccessibilityNodeInfo) {
        super.onInitializeAccessibilityNodeInfo(info)
        if (binary) {
            info.className = android.widget.Switch::class.java.name
            info.isCheckable = true
            info.isChecked = amount == 1f
        } else {
            info.className = android.widget.SeekBar::class.java.name
            info.rangeInfo = rangeInfo(amount)
            if (isEnabled) {
                info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS)
                if (amount > 0f) info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD)
                if (amount < 1f) info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD)
            }
        }
    }
    override fun performAccessibilityAction(action: Int, arguments: Bundle?): Boolean {
        if (!binary && isEnabled) when (action) {
            AccessibilityNodeInfo.ACTION_SCROLL_FORWARD -> return adjust(1)
            AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD -> return adjust(-1)
            AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS.id -> {
                val key = AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE
                if (arguments?.containsKey(key) != true) return false
                commit(arguments.getFloat(key))
                return true
            }
        }
        return super.performAccessibilityAction(action, arguments)
    }
    override fun setEnabled(enabled: Boolean) {
        if (!enabled) release(true)
        super.setEnabled(enabled)
        alpha = if (enabled) 1f else .45f
    }
    override fun onDetachedFromWindow() {
        release(true)
        super.onDetachedFromWindow()
    }
}

@Suppress("DEPRECATION")
internal fun rangeInfo(value: Float) = AccessibilityNodeInfo.RangeInfo.obtain(
    AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, 0f, 1f, value)

class Toggle(c: Context) : Track(c, true) {
    var checked: Boolean
        get() = amount == 1f
        set(v) { assign(if (v) 1f else 0f) }
    var onChange: ((Boolean) -> Unit)? = null
    override fun changed(v: Float) { onChange?.invoke(v == 1f) }
}

class Slider(c: Context) : Track(c, false) {
    var value: Float
        get() = amount
        set(v) { assign(v) }
    /** Số khoảng bằng nhau. 0 cho phép kéo liên tục. */
    var steps: Int
        get() = divisions
        set(v) { divisions = v.coerceAtLeast(0); assign(value); invalidate() }
    var onChange: ((Float) -> Unit)? = null
    var onDone: ((Float) -> Unit)? = null
    override fun changed(v: Float) { onChange?.invoke(v) }
    override fun done() { onDone?.invoke(value) }
}
