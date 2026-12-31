package com.vigil.engine.ui.shell

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.widget.LinearLayout
import com.vigil.engine.Look
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Palette
import com.vigil.engine.ui.theme.Ui
import kotlin.math.abs

internal class WindowLights(c: Context, private val host: WindowHost, private val activate: () -> Unit) :
    LinearLayout(c) {
    private val line = Ui.dp(c, Dim.FOCUS)
    private val slop = ViewConfiguration.get(c).scaledTouchSlop
    private var col: Palette = Ui.colors(c)
    var front = false
        set(value) {
            if (field == value) return
            field = value
            refresh()
        }
    fun restyle() {
        col = Ui.colors(context)
        lamps[0] = col.red
        lamps[1] = col.yellow
        lamps[2] = col.green
        refresh()
    }
    private val cell = Ui.px(c, Dim.LIGHT + Dim.LIGHT_GAP)
    private val dot = Ui.dp(c, Dim.LIGHT) / 2
    private val lamps = intArrayOf(col.red, col.yellow, col.green)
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
                    val symbols = held || this@WindowLights.isHovered || isFocused || isPressed
                    brush.color = if (front || symbols) lamps[i] else col.edge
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

    private fun refresh() {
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
