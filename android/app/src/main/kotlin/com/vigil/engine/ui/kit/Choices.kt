package com.vigil.engine.ui.kit

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.TextView
import com.vigil.engine.Look
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui

class Stepper(c: Context) : KitLine(c) {
    private val less = IconButton(c, Icon.MINUS, Look.t("Giảm", "Decrease"))
    private val more = IconButton(c, Icon.PLUS, Look.t("Tăng", "Increase"))
    private val number = label(c, Type.BODY, 500)
    var onChange: ((Int) -> Unit)? = null
    var min = 0
        set(v) { field = v.coerceAtMost(max); value = value }
    var max = 100
        set(v) { field = v.coerceAtLeast(min); value = value }
    var value = 0
        set(v) {
            field = v.coerceIn(min, max)
            number.text = field.toString()
            less.isEnabled = isEnabled && field > min
            more.isEnabled = isEnabled && field < max
        }
    init {
        setSurface(rounded(Ui.colors(c).fill))
        number.minimumWidth = px(Dim.HIT)
        number.gravity = Gravity.CENTER
        number.accessibilityLiveRegion = ACCESSIBILITY_LIVE_REGION_POLITE
        addView(less)
        addView(number)
        addView(more)
        less.setOnClickListener { if (value > min) { value--; onChange?.invoke(value) } }
        more.setOnClickListener { if (value < max) { value++; onChange?.invoke(value) } }
        value = 0
    }
    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        value = value
    }
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (isEnabled && event.action == KeyEvent.ACTION_DOWN) {
            if (event.keyCode == KeyEvent.KEYCODE_DPAD_UP && more.isEnabled) return more.performClick()
            if (event.keyCode == KeyEvent.KEYCODE_DPAD_DOWN && less.isEnabled) return less.performClick()
        }
        return super.dispatchKeyEvent(event)
    }
}

open class Check(c: Context, text: String = Look.t("Chọn", "Select"), private val radio: Boolean = false) : TextView(c) {
    private val col = Ui.colors(c)
    private val pen = Paint(Paint.ANTI_ALIAS_FLAG)
    private val d = resources.displayMetrics.density
    var checked: Boolean
        get() = isSelected
        set(v) { isSelected = v; invalidate() }
    var onChange: ((Boolean) -> Unit)? = null
    init {
        Ui.style(this)
        this.text = text
        gravity = Gravity.CENTER_VERTICAL
        setPadding(px(Dim.HIT), px(Dim.SPACE), px(Dim.GAP), px(Dim.SPACE))
        interactive(text)
        buttonRole(if (radio) android.widget.RadioButton::class.java.name else android.widget.CheckBox::class.java.name)
        setOnClickListener {
            if (!radio || !checked) { checked = !checked; onChange?.invoke(checked) }
        }
    }
    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val x = Dim.HIT*d/2
        val y = height / 2f
        val r = Dim.PLATE_GLYPH*d/2
        val k = if (radio) r else Dim.inner(Dim.CONTROL_R, Dim.STROKE)*d
        pen.style = if (checked) Paint.Style.FILL else Paint.Style.STROKE
        pen.strokeWidth = Dim.CHECK_STROKE*d
        pen.color = if (checked) col.accent else col.text2
        canvas.drawRoundRect(x-r, y-r, x+r, y+r, k, k, pen)
        if (checked) {
            pen.color = col.onAccent
            if (radio) canvas.drawCircle(x, y, Dim.SPACE*d, pen)
            else Icon.CHECK.draw(canvas, x, y, Dim.PLATE_GLYPH*d, col.onAccent)
        }
    }
    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        alpha = if (enabled) 1f else .45f
    }
}

class Radio(c: Context, text: String = Look.t("Chọn", "Select")) : Check(c, text, true)

class Progress(c: Context, val ring: Boolean = false) : View(c) {
    private val col = Ui.colors(c)
    private val pen = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        strokeCap = Paint.Cap.ROUND
        strokeWidth = Ui.dp(c, Dim.SPACE)
        style = Paint.Style.STROKE
    }
    private var shown = 0f
    private val move = Move(this, .28f, 1f) { shown = fraction(it); invalidate() }
    var value = 0f
        set(v) { field = fraction(v); move.to(field) }
    init {
        interactive(Look.t("Tiến độ", "Progress"))
        isClickable = false
        accessibilityDelegate = null
    }
    override fun onMeasure(w: Int, h: Int) {
        setMeasuredDimension(resolveSize(if (ring) minimumWidth else px(Dim.SIDEBAR), w), resolveSize(minimumHeight, h))
    }
    override fun onDraw(canvas: Canvas) {
        val cx = width / 2f
        val cy = height / 2f
        val r = minOf(cx, cy) * .68f
        val pad = pen.strokeWidth
        pen.color = col.select
        if (ring) canvas.drawCircle(cx, cy, r, pen) else canvas.drawLine(pad, cy, width-pad, cy, pen)
        if (shown <= 0f) return
        pen.color = col.accent
        if (ring) canvas.drawArc(cx-r, cy-r, cx+r, cy+r, -90f, 360*shown, false, pen)
        else canvas.drawLine(pad, cy, pad + (width - 2*pad)*shown, cy, pen)
    }
    override fun onInitializeAccessibilityNodeInfo(info: AccessibilityNodeInfo) {
        super.onInitializeAccessibilityNodeInfo(info)
        info.className = android.widget.ProgressBar::class.java.name
        info.rangeInfo = rangeInfo(value)
    }
    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        alpha = if (enabled) 1f else .45f
    }
}
