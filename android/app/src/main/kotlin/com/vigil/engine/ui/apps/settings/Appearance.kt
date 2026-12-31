package com.vigil.engine.ui.apps.settings

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.view.GestureDetector
import android.view.MotionEvent
import android.view.Gravity
import android.view.View
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.*

internal class ModeTile(c: Context, private val mode: String, selected: Boolean) : View(c) {
    private val theme = Ui.colors(c)
    private val ink = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
    private val area = Rect()
    private val r = Ui.dp(c, Dim.CONTROL_R)
    private val gap = Ui.dp(c, Dim.SPACE)
    private val border = Ui.dp(c, Dim.STROKE)
    private val light = Accent.GRAPHITE
    var image: Bitmap? = null
        set(value) { field = value; invalidate() }
    init {
        setSurface(rounded(theme.fill))
        clipToOutline = true
        isSelected = selected
    }
    override fun onDraw(canvas: Canvas) {
        val w = width.toFloat()
        val h = height.toFloat()
        area.set(0, 0, width, height)
        image?.let { canvas.drawBitmap(it, null, area, ink) }
        ink.color = theme.scrim
        if (mode != "light") canvas.drawRect(if (mode == "auto") w/2 else 0f, 0f, w, h, ink)
        for (i in 0..1) {
            if (mode == "light" && i == 1 || mode == "dark" && i == 0) continue
            val left = if (mode == "auto") i*w*.5f + w*.06f else w*.2f
            val right = if (mode == "auto") left + w*.38f else w + r
            val bar = left + (right-left)*.31f
            ink.color = if (i == 0) theme.onAccent else Accent.BLUE.light
            canvas.drawRoundRect(left, h*.28f, right, h+r, r, r, ink)
            ink.color = if (i == 0) light.dark else light.light
            canvas.drawRoundRect(left, h*.28f, bar+r, h+r, r, r, ink)
            ink.color = if (i == 0) theme.onAccent else theme.text.let { if (theme.dark) theme.window else it }
            canvas.drawRect(bar, h*.28f, right, h, ink)
            for (j in 0..2) {
                ink.color = if (j == 0) theme.accent else theme.fill
                val y = (.45f + .19f*j)*h
                canvas.drawRoundRect(left+gap, y, bar-gap, y+h*.10f, r, r, ink)
            }
        }
        if (isSelected) {
            ink.style = Paint.Style.STROKE
            ink.strokeWidth = border
            ink.color = theme.accent
            canvas.drawRoundRect(border/2, border/2, w-border/2, h-border/2, r, r, ink)
            ink.style = Paint.Style.FILL
        }
    }
}

internal fun modePicker(c: Context, row: Setting, current: Any?, tiles: MutableList<ModeTile>, pick: (Any) -> Unit) =
    LinearLayout(c).apply {
        val pad = px(Dim.ROW_PAD)
        setPadding(pad, px(Dim.GAP), pad, px(Dim.GAP))
        row.options.forEachIndexed { index, option ->
            val name = option.label.text()
            val selected = option.value == current
            val tile = ModeTile(c, option.value as String, selected)
            tiles.add(tile)
            val cell = LinearLayout(c).apply {
                orientation = LinearLayout.VERTICAL
                interactive(name)
                buttonRole(android.widget.RadioButton::class.java.name)
                isSelected = selected
                addView(tile, MATCH, px(Dim.HIT))
                addView(label(c, Type.BODY, 500).apply {
                    text = name
                    gravity = Gravity.CENTER
                    setPadding(0, px(Dim.SPACE), 0, 0)
                }, MATCH, WRAP)
                setOnClickListener { if (!selected) pick(option.value) }
            }
            addView(cell, LinearLayout.LayoutParams(0, WRAP, 1f).apply { if (index > 0) marginStart = pad })
        }
    }

private class Dot(c: Context, color: Int, selected: Boolean, name: String) : View(c) {
    private val ink = Paint(Paint.ANTI_ALIAS_FLAG).apply { this.color = color }
    private val check = Ui.colors(c).onAccent
    private val radius = Ui.dp(c, Dim.ROW_PAD)
    private val stroke = Ui.dp(c, Dim.STROKE)
    init {
        interactive(name)
        buttonRole(android.widget.RadioButton::class.java.name)
        isSelected = selected
    }
    override fun onDraw(canvas: Canvas) {
        val x = width/2f
        val y = height/2f
        canvas.drawCircle(x, y, radius, ink)
        if (isSelected) {
            ink.style = Paint.Style.STROKE
            ink.strokeWidth = stroke
            canvas.drawCircle(x, y, radius + stroke*1.5f, ink)
            ink.style = Paint.Style.FILL
            Icon.CHECK.draw(canvas, x, y, radius*1.5f, check)
        }
    }
}

internal fun accents(c: Context, row: Setting, current: Any?, pick: (Any) -> Unit) = KitLine(c).apply {
    val theme = Ui.colors(c)
    setPadding(px(Dim.ROW_PAD), 0, px(Dim.ROW_PAD), 0)
    minimumHeight = px(Dim.ROW)
    addView(label(c).apply { text = row.title.text() }, LinearLayout.LayoutParams(0, WRAP, 1f))
    val strip = KitLine(c)
    for (accent in Accent.entries) {
        val color = if (theme.dark) accent.dark else accent.light
        strip.addView(Dot(c, color, accent.key == current, Words(accent.vi, accent.en).text()).apply {
            setOnClickListener { if (!isSelected) pick(accent.key) }
        }, px(Dim.HIT), px(Dim.HIT))
    }
    addView(HorizontalScrollView(c).apply { addView(strip) }, WRAP, WRAP)
}

internal fun percent(c: Context, row: Setting, now: Int, pick: (Int) -> Unit) = KitLine(c).apply {
    val amount = label(c, Type.NOTE, 400, Ui.colors(c).text2).apply {
        gravity = Gravity.END
        text = "$now%"
    }
    addView(amount, px(Dim.HIT), WRAP)
    addView(Slider(c).apply {
        contentDescription = row.title.text()
        steps = row.divisions
        value = row.sliderPosition(now)
        onChange = {
            val n = row.sliderPercent(it)
            amount.text = "$n%"
            pick(n)
        }
        if (row.key == Ui.ICON_SCALE) {
            val hint = Words("Bấm đúp để về 100%", "Double-tap to reset to 100%").text()
            tooltipText = hint
            contentDescription = row.title.text() + ". " + hint
            val taps = GestureDetector(c, object : GestureDetector.SimpleOnGestureListener() {
                override fun onDown(e: MotionEvent) = false
                override fun onDoubleTap(e: MotionEvent): Boolean {
                    val reset = row.percent(row.default)
                    value = row.sliderPosition(reset)
                    amount.text = "$reset%"
                    pick(reset)
                    return true
                }
                override fun onDoubleTapEvent(e: MotionEvent) = true
            }).apply { setIsLongpressEnabled(false) }
            // Let Track handle the first tap and all drags. Consume the entire second tap.
            setOnTouchListener { _, event -> taps.onTouchEvent(event) }
        }
    }, px(144), WRAP)
}
