package com.vigil.engine.ui.kit

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.view.View
import android.widget.FrameLayout
import android.widget.LinearLayout
import com.vigil.engine.Look
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui
import kotlin.math.roundToInt

internal class Emblem(c: Context, val symbol: Icon, private val plate: Int? = null) : View(c) {
    private val col = Ui.colors(c)
    private val p = Paint(Paint.ANTI_ALIAS_FLAG)
    private val d = resources.displayMetrics.density
    var tint = col.accent
        set(value) { field = value; invalidate() }
    init { importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO }
    override fun onDraw(canvas: Canvas) {
        val x = width / 2f
        val y = height / 2f
        val r = Dim.SIDE_ICON * d / 2
        if (plate != null) {
            p.color = plate
            val curve = Dim.CONTROL_R*d
            canvas.drawRoundRect(x-r, y-r, x+r, y+r, curve, curve, p)
        }
        symbol.draw(canvas, x, y, if (plate == null) Dim.GLYPH*d else Dim.PLATE_GLYPH*d, if (plate == null) tint else col.onAccent)
    }
}

class Row(c: Context) : KitLine(c) {
    private val col = Ui.colors(c)
    private val name = label(c)
    private val detail = label(c, Type.NOTE, 400, col.text2)
    private val leading = FrameLayout(c)
    private val infoButton = IconButton(c, Icon.INFO, Look.t("Thông tin", "Information"))
    private val pad = px(Dim.ROW_PAD)
    internal val indent get() = pad + if (icon == null) 0 else leading.width
    private val slot = object : KitLine(c) {
        override fun onMeasure(w: Int, h: Int) {
            val bound = MeasureSpec.getSize(w)
            val limit = if (MeasureSpec.getMode(w) == MeasureSpec.UNSPECIFIED) w
                else MeasureSpec.makeMeasureSpec((bound * .57f).roundToInt(), MeasureSpec.AT_MOST)
            super.onMeasure(limit, h)
        }
    }
    var title = ""
        set(v) {
            field = v
            name.text = v
            if (isClickable) contentDescription = v
            infoButton.contentDescription = Look.t("Thông tin", "Information") + " · " + v
            if (right is Track || right is Progress) right?.contentDescription = v
        }
    var note = ""
        set(v) { field = v; detail.text = v; detail.visibility = if (v.isEmpty()) GONE else VISIBLE }
    var icon: Icon? = null
        set(v) {
            field = v
            leading.removeAllViews()
            if (v != null) leading.addView(Emblem(context, v), px(Dim.SIDE_ICON), px(Dim.SIDE_ICON))
            leading.visibility = if (v == null) GONE else VISIBLE
        }
    @get:JvmName("getRightView")
    @set:JvmName("setRightView")
    var right: View? = null
        set(v) {
            field = v
            slot.removeAllViews()
            if (v != null) {
                if (v is Track || v is Progress) v.contentDescription = title
                slot.addView(v, WRAP, WRAP)
            }
            slot.visibility = if (v == null) GONE else VISIBLE
        }
    var info: (() -> Unit)? = null
        set(v) { field = v; infoButton.visibility = if (v == null) GONE else VISIBLE }
    var onClick: (() -> Unit)? = null
        set(v) {
            field = v
            if (v != null) {
                interactive(title)
                setOnClickListener { onClick?.invoke() }
            } else {
                setOnClickListener(null)
                isClickable = false
                isFocusable = false
                foreground = null
                contentDescription = null
                accessibilityDelegate = null
            }
        }
    internal var grouped = false
    private var extent = 1f
    private var desired = VISIBLE
    private val resize = Move(this, .28f, 1f) {
        extent = fraction(it)
        alpha = extent * if (isEnabled) 1f else .55f
        requestLayout()
    }
    private fun finishVisibility() {
        super.setVisibility(desired)
        alpha = if (isEnabled) 1f else .55f
    }
    override fun setVisibility(visibility: Int) {
        if (!grouped || !isAttachedToWindow || !isLaidOut && width == 0 ||
            visibility == INVISIBLE || this.visibility == INVISIBLE) {
            desired = visibility
            if (grouped) resize.snap(if (visibility == GONE && !resize.calm) 0f else 1f)
            super.setVisibility(visibility)
            return
        }
        if (visibility == desired) return
        desired = visibility
        if (visibility == VISIBLE) {
            super.setVisibility(VISIBLE)
            if (resize.calm) alpha = 0f
        }
        if (resize.calm) {
            animate().cancel()
            animate().alpha(if (visibility == GONE) 0f else if (isEnabled) 1f else .55f)
                .setDuration(150).withEndAction { finishVisibility() }.start()
        } else resize.to(if (visibility == GONE) 0f else 1f) { finishVisibility() }
    }
    override fun onMeasure(w: Int, h: Int) {
        super.onMeasure(w, h)
        if (extent != 1f) setMeasuredDimension(measuredWidth, (measuredHeight * extent).roundToInt())
    }
    override fun onDetachedFromWindow() {
        animate().cancel()
        if (grouped) finishVisibility()
        super.onDetachedFromWindow()
    }
    init {
        resize.snap(1f)
        minimumHeight = px(Dim.ROW)
        setPadding(pad, 0, pad, 0)
        addView(leading, px(Dim.SIDE_ICON + Dim.GAP), px(Dim.SIDE_ICON))
        val text = LinearLayout(c).apply {
            orientation = VERTICAL
            setPadding(0, px(Dim.SPACE), px(Dim.GAP), px(Dim.SPACE))
            addView(name)
            addView(detail)
        }
        addView(text, LayoutParams(0, WRAP, 1f))
        addView(infoButton)
        addView(slot)
        infoButton.setOnClickListener { info?.invoke() }
        note = ""
        icon = null
        info = null
        right = null
    }
}

class Group(c: Context) : KitLine(c) {
    private val col = Ui.colors(c)
    private val heading = label(c, Type.SECTION, 600, col.text2)
    private val tail = label(c, Type.NOTE, 400, col.text2)
    private val line = Paint().apply { color = col.line; strokeWidth = maxOf(1f, Ui.dp(c, Dim.HAIRLINE)) }
    private val rows = object : KitLine(c) {
        override fun dispatchDraw(canvas: Canvas) {
            super.dispatchDraw(canvas)
            var previous = false
            for (i in 0 until childCount) {
                val item = getChildAt(i) as Row
                if (item.visibility != VISIBLE || item.height == 0) continue
                if (previous) canvas.drawLine(item.indent.toFloat(), item.y, width.toFloat(), item.y, line)
                previous = true
            }
        }
    }
    var header = ""
        set(v) { field = v; heading.text = v; heading.visibility = if (v.isBlank()) GONE else VISIBLE }
    var footer = ""
        set(v) { field = v; tail.text = v; tail.visibility = if (v.isBlank()) GONE else VISIBLE }
    init {
        orientation = VERTICAL
        val pad = px(Dim.ROW_PAD)
        heading.setPadding(pad, 0, pad, px(Dim.GAP))
        heading.isAccessibilityHeading = true
        tail.setPadding(pad, px(Dim.GAP), pad, 0)
        rows.orientation = VERTICAL
        rows.setSurface(rounded(col.group, Dim.GROUP_R))
        rows.clipToOutline = true
        addView(heading, MATCH, WRAP)
        addView(rows, MATCH, WRAP)
        addView(tail, MATCH, WRAP)
        header = ""
        footer = ""
    }
    fun add(row: Row) {
        row.grouped = true
        rows.addView(row, MATCH, WRAP)
    }

    fun show(row: Row, visible: Boolean) {
        require(row.parent === rows)
        row.visibility = if (visible) VISIBLE else GONE
    }
}
