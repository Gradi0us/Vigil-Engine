package com.vigil.engine.ui.kit

import android.content.Context
import android.graphics.drawable.InsetDrawable
import android.view.Gravity
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import com.vigil.engine.ui.glass.Backdrop
import com.vigil.engine.ui.glass.GlassPane
import com.vigil.engine.ui.glass.GlassStyle
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui
import kotlin.math.abs

/** Lớp phủ cùng cửa sổ để nút mở vẫn nhận được phần còn lại của lần chạm. */
class MenuPopup(c: Context, var items: List<Item>, private vararg val behind: Backdrop) :
    FrameLayout(c), View.OnAttachStateChangeListener {
    data class Item(
        val title: String, val icon: Icon? = null, val checked: Boolean = false,
        val shortcut: String = "", val enabled: Boolean = true,
        val children: List<Item> = emptyList(), val action: (() -> Unit)? = null
    ) {
        companion object { val separator = Item("", enabled = false) }
    }

    private val col = Ui.colors(c)
    private val pad = px(Dim.SPACE)
    private val slop = ViewConfiguration.get(c).scaledTouchSlop
    private val xy = IntArray(2)
    private val panels = ArrayList<Panel>()
    private var anchor: View? = null
    private var downX = 0f
    private var downY = 0f
    private var moved = false
    private var closing = false
    private var blink: View? = null
    private var pending: (() -> Unit)? = null
    private var edge: Panel? = null
    private var delta = 0
    private var touchX = 0
    private var touchY = 0
    private var anchorX = 0
    private var anchorY = 0
    private val scroll = object : Runnable {
        override fun run() {
            val panel = edge ?: return
            panel.list.scrollBy(0, delta)
            point(touchX, touchY)
        }
    }
    private val finish = Runnable {
        val action = pending
        removeNow()
        action?.invoke()
    }
    private val closeAfterBlink = Runnable {
        blink?.alpha = 1f
        fadeAway(finish)
    }

    private inner class Panel(val data: List<Item>, val depth: Int) :
        GlassPane(this@MenuPopup.context, GlassStyle.MENU, *this@MenuPopup.behind) {
        val column = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, pad, pad, pad)
        }
        val list = ScrollView(context)
        val selection = rounded(col.select)
        val allowed = BooleanArray(data.size) { data[it].enabled && data[it] !== Item.separator }
        var hot = -1
        var leftPx = 0
        var topPx = 0
        init {
            minimumWidth = px(Dim.SIDEBAR)
            data.forEachIndexed { i, item ->
                if (item === Item.separator) {
                    val line = View(context)
                    line.setSurface(InsetDrawable(rounded(col.line), pad, pad, pad, pad))
                    column.addView(line, MATCH, 2*pad + maxOf(1, px(Dim.HAIRLINE)))
                } else {
                    val row = KitLine(context)
                    row.interactive(listOf(item.title, item.shortcut).joinToString(" ").trim())
                    row.setPadding(pad, pad, pad, pad)
                    row.isSelected = item.checked
                    row.isEnabled = item.enabled
                    val mark = if (item.checked) Icon.CHECK else item.icon
                    row.addView(if (mark == null) View(context) else Emblem(context, mark), px(Dim.SIDE_ICON), px(Dim.SIDE_ICON))
                    val text = label(context).apply { this.text = item.title; setPadding(pad, 0, pad, 0) }
                    row.addView(text, LinearLayout.LayoutParams(WRAP, WRAP, 1f))
                    if (item.children.isNotEmpty()) row.addView(Emblem(context, Icon.CHEVRON_RIGHT), px(Dim.GLYPH), px(Dim.GLYPH))
                    else if (item.shortcut.isNotEmpty()) row.addView(label(context, Type.NOTE, 400, col.text2).apply {
                        this.text = item.shortcut
                    })
                    row.setOnFocusChangeListener { _, has -> if (has) highlight(i) }
                    row.setOnHoverListener { _, event ->
                        if (event.actionMasked == MotionEvent.ACTION_HOVER_ENTER && allowed[i] && !closing) {
                            highlight(i)
                            if (item.children.isNotEmpty()) branch()
                        }
                        false
                    }
                    row.setOnClickListener { highlight(i); choose() }
                    column.addView(row, MATCH, WRAP)
                }
            }
            list.addView(column, MATCH, WRAP)
            addView(list, MATCH, MATCH)
        }
        fun highlight(i: Int, focus: Boolean = false) {
            if (hot != i) {
                trim(depth + 1)
                if (hot >= 0) column.getChildAt(hot).setSurface(null)
                hot = i
                if (hot >= 0) column.getChildAt(hot).setSurface(selection)
            }
            if (focus && hot >= 0) {
                val row = column.getChildAt(hot)
                row.requestFocus()
                if (row.top < list.scrollY) list.scrollTo(0, row.top)
                if (row.bottom > list.scrollY + measuredHeight) list.scrollTo(0, row.bottom - measuredHeight)
            }
        }
        fun move(dir: Int) {
            highlight(nextChoice(if (hot < 0 && dir < 0) 0 else hot, dir, allowed), true)
        }
        fun branch(): Panel? {
            if (hot < 0 || data[hot].children.isEmpty()) return null
            if (panels.size > depth + 1) return panels[depth + 1]
            val y = topPx + column.getChildAt(hot).top - list.scrollY - pad
            return open(data[hot].children, leftPx, y, y, measuredWidth, -1)
        }
        fun choose() {
            if (hot < 0 || closing || !allowed[hot] || !this@MenuPopup.isEnabled) return
            if (data[hot].children.isNotEmpty()) { branch()?.move(1); return }
            closing = true
            stopScroll()
            pending = data[hot].action
            blink = column.getChildAt(hot)
            blink?.alpha = .28f
            postDelayed(closeAfterBlink, 85)
        }
    }

    private fun open(data: List<Item>, x: Int, y: Int, bottom: Int, parentWidth: Int, selected: Int): Panel {
        val panel = Panel(data, panels.size)
        val host = parent as FrameLayout
        val maxW = minOf(host.width, px(Dim.SIDEBAR * 2))
        panel.measure(MeasureSpec.makeMeasureSpec(maxW, MeasureSpec.AT_MOST),
            MeasureSpec.makeMeasureSpec(host.height, MeasureSpec.AT_MOST))
        val w = panel.measuredWidth
        var h = panel.measuredHeight
        panel.layout(0, 0, w, h)
        val chosen = panel.column.getChildAt(selected)
        val center = if (chosen == null) -1 else (chosen.top + chosen.bottom) / 2
        if (chosen != null) {
            val mid = ((y + bottom) / 2).coerceIn(0, host.height)
            h = menuHeight(mid, center, panel.column.measuredHeight, host.height)
            panel.measure(MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(h, MeasureSpec.EXACTLY))
            panel.layout(0, 0, w, h)
        }
        panel.leftPx = menuLeft(x, w, host.width, parentWidth)
        panel.topPx = menuTop(y, bottom, h, host.height, if (parentWidth > 0) 0 else center)
        if (chosen != null) {
            panel.list.scrollTo(0, center - (y + bottom) / 2 + panel.topPx)
            if (panel.allowed[selected]) panel.highlight(selected)
        }
        panels.add(panel)
        addView(panel, LayoutParams(w, h, Gravity.TOP or Gravity.LEFT).apply {
            leftMargin = panel.leftPx
            topMargin = panel.topPx
        })
        return panel
    }

    fun show(button: View, selected: Int = -1) {
        if (!isEnabled || !button.isEnabled || parent != null || items.isEmpty()) return
        val host = button.rootView.findViewById<FrameLayout>(android.R.id.content) ?: return
        if (host.height <= 0 || host.width <= 0) return
        button.getLocationOnScreen(xy)
        val x = xy[0]
        val y = xy[1]
        host.getLocationOnScreen(xy)
        val top = y - xy[1]
        anchorX = xy[0]
        anchorY = xy[1]
        alpha = 1f
        closing = false
        anchor = button
        button.addOnAttachStateChangeListener(this)
        isFocusableInTouchMode = true
        isClickable = true
        host.addView(this, MATCH, MATCH)
        elevation = Ui.dp(context, Dim.DOCK_CELL)
        requestFocus()
        val panel = open(items, x - xy[0], top, top + button.height, 0, selected)
        if (!isInTouchMode) {
            if (panel.hot >= 0) panel.highlight(panel.hot, true) else panel.move(1)
        }
    }

    fun bind(button: View, selected: () -> Int = { -1 }) {
        button.setOnClickListener { show(it, selected()) }
        button.setOnTouchListener { v, event ->
            if (!v.isEnabled || !isEnabled) false
            else {
                when (event.actionMasked) {
                    MotionEvent.ACTION_DOWN -> {
                        downX = event.rawX
                        downY = event.rawY
                        moved = false
                        v.isPressed = true
                        v.parent?.requestDisallowInterceptTouchEvent(true)
                        show(v, selected())
                    }
                    MotionEvent.ACTION_MOVE -> {
                        if (abs(event.rawX-downX) > slop || abs(event.rawY-downY) > slop) moved = true
                        if (moved) {
                            point(event.rawX.toInt()-anchorX, event.rawY.toInt()-anchorY)
                        }
                    }
                    MotionEvent.ACTION_CANCEL, MotionEvent.ACTION_UP -> {
                        v.isPressed = false
                        v.parent?.requestDisallowInterceptTouchEvent(false)
                        stopScroll()
                        if (event.actionMasked == MotionEvent.ACTION_CANCEL) dismiss()
                        else if (moved) {
                            point(event.rawX.toInt()-anchorX, event.rawY.toInt()-anchorY)
                            stopScroll()
                            val panel = panels.lastOrNull()
                            if (panel == null || panel.hot < 0) dismiss() else panel.choose()
                        } else v.performClick()
                    }
                }
                true
            }
        }
    }

    private fun point(x: Int, y: Int) {
        stopScroll()
        if (closing) return
        for (n in panels.lastIndex downTo 0) {
            val panel = panels[n]
            val local = y - panel.topPx
            if (x !in panel.leftPx until panel.leftPx + panel.measuredWidth || local !in 0 until panel.measuredHeight) continue
            val rowY = local + panel.list.scrollY
            var found = -1
            for (i in panel.data.indices) {
                val row = panel.column.getChildAt(i)
                if (rowY in row.top until row.bottom && panel.allowed[i]) { found = i; break }
            }
            panel.highlight(found)
            delta = when {
                local < pad*4 -> -pad
                local > panel.measuredHeight - pad*4 -> pad
                else -> 0
            }
            if (delta != 0 && panel.list.canScrollVertically(delta)) {
                touchX = x
                touchY = y
                edge = panel
                postOnAnimation(scroll)
            } else panel.branch()
            return
        }
        panels.lastOrNull()?.highlight(-1)
    }
    private fun stopScroll() { removeCallbacks(scroll); edge = null }
    override fun onInterceptTouchEvent(ev: MotionEvent): Boolean = closing || !isEnabled
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val panel = panels.lastOrNull() ?: return super.dispatchKeyEvent(event)
        if (closing) return true
        if (event.action != KeyEvent.ACTION_DOWN) return super.dispatchKeyEvent(event)
        when (event.keyCode) {
            KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BACK -> dismiss()
            KeyEvent.KEYCODE_DPAD_UP -> panel.move(-1)
            KeyEvent.KEYCODE_DPAD_DOWN -> panel.move(1)
            KeyEvent.KEYCODE_DPAD_RIGHT -> panel.branch()?.move(1)
            KeyEvent.KEYCODE_DPAD_LEFT -> if (panels.size > 1) {
                trim(panels.size - 1)
                panels.last().run { highlight(hot, true) }
            }
            KeyEvent.KEYCODE_TAB -> panel.move(if (event.isShiftPressed) -1 else 1)
            else -> if (event.confirm()) panel.choose() else {
                val shortcut = KeyEvent.keyCodeToString(event.keyCode).removePrefix("KEYCODE_")
                val key = (if (event.isCtrlPressed) "Ctrl+" else "") +
                    (if (event.isAltPressed) "Alt+" else "") +
                    (if (event.isShiftPressed) "Shift+" else "") + shortcut
                val index = panel.data.indexOfFirst { it.enabled && it.shortcut.equals(key, true) }
                if (index < 0) return super.dispatchKeyEvent(event)
                panel.highlight(index, true)
                panel.choose()
            }
        }
        return true
    }
    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (event.actionMasked == MotionEvent.ACTION_DOWN) dismiss()
        return true
    }
    fun dismiss() {
        if (closing || parent == null) return
        closing = true
        stopScroll()
        fadeAway(finish)
    }
    private fun trim(count: Int) {
        while (panels.size > count) removeView(panels.removeAt(panels.lastIndex))
    }
    private fun removeNow() {
        val button = anchor
        (parent as? FrameLayout)?.removeView(this)
        if (!isInTouchMode) button?.requestFocus()
    }
    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        if (!enabled) dismiss()
    }
    override fun onViewAttachedToWindow(v: View) = Unit
    override fun onViewDetachedFromWindow(v: View) { removeNow() }
    override fun onDetachedFromWindow() {
        stopScroll()
        removeCallbacks(closeAfterBlink)
        animate().cancel()
        anchor?.removeOnAttachStateChangeListener(this)
        anchor = null
        pending = null
        blink = null
        trim(0)
        super.onDetachedFromWindow()
    }
}
