package com.vigil.engine.ui.play

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.widget.LinearLayout
import android.widget.LinearLayout.LayoutParams as Line
import android.widget.TextView
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.Icon
import com.vigil.engine.ui.kit.IconButton
import com.vigil.engine.ui.kit.PushButton
import com.vigil.engine.ui.kit.interactive
import com.vigil.engine.ui.kit.rounded
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui

internal class MenuPanel(c: Context, val size: MenuLayout) : LinearLayout(c) {
    val colors = Ui.colors(c)
    private val gap = size.gap
    private val space = px(Dim.GAP)
    private val pad = px(Dim.ROW_PAD)
    private fun px(dp: Float) = Ui.px(context, dp)
    private fun tint(color: Int) = Color.argb(Color.alpha(colors.fill), Color.red(color),
        Color.green(color), Color.blue(color))

    init {
        orientation = VERTICAL
        isClickable = true
        isFocusable = false
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
        background = rounded(colors.window, Dim.WINDOW_R).apply {
            setStroke(px(Dim.HAIRLINE).coerceAtLeast(1), this@MenuPanel.colors.edge)
            alpha = 246
        }
        setPadding(pad, gap, pad, gap)
    }

    private fun label(value: String, sp: Float, weight: Int, ink: Int) =
        Ui.style(TextView(context), sp, weight, ink).apply {
            text = value
            gravity = Gravity.CENTER_VERTICAL
            maxLines = 1
            ellipsize = TextUtils.TruncateAt.END
            if (sp > Type.NOTE) setAutoSizeTextTypeUniformWithConfiguration(
                Type.NOTE.toInt(), sp.toInt(), 1, TypedValue.COMPLEX_UNIT_SP)
        }

    private fun glyph(icon: Icon, ink: Int, side: Float = Dim.GLYPH) = object : View(context) {
        private val span = Ui.dp(context, side)
        override fun onDraw(canvas: Canvas) = icon.draw(canvas, width / 2f, height / 2f, span, ink)
    }

    private fun line() = LinearLayout(context).apply {
        gravity = Gravity.CENTER_VERTICAL
        isBaselineAligned = false
    }

    private fun LinearLayout.slot(child: View, margin: Int = 0) {
        addView(child, Line(0, -1, 1f).apply { leftMargin = margin })
    }

    fun header(title: String, back: (() -> Unit)? = null, page: MenuPage? = null,
               flip: (Int) -> Unit = {}) {
        val bar = line()
        if (back == null) {
            val badge = glyph(Icon.GAMEPAD, colors.onAccent, Dim.SIDE_ICON)
            badge.background = rounded(colors.accent, Dim.GROUP_R)
            bar.addView(badge, px(Dim.LOGO), px(Dim.LOGO))
        } else {
            bar.addView(IconButton(context, Icon.CHEVRON_LEFT, t("Trở về", "Go back")).apply {
                setOnClickListener { back() }
            }, size.hit, -1)
        }
        bar.slot(label(title, Type.HEAD, 600, colors.text), if (back == null) space else 0)
        if (page != null && page.last > 0) {
            fun arrow(icon: Icon, desc: String, offset: Int) {
                val button = IconButton(context, icon, desc)
                button.tag = desc
                button.isEnabled = page.index + offset in 0..page.last
                button.setOnClickListener { flip(page.index + offset) }
                bar.addView(button, size.hit, -1)
            }
            arrow(Icon.CHEVRON_LEFT, t("Trang trước", "Previous page"), -1)
            bar.addView(label("${page.index + 1} / ${page.last + 1}", Type.SECTION, 500, colors.text2))
            arrow(Icon.CHEVRON_RIGHT, t("Trang sau", "Next page"), 1)
        }
        addView(bar, -1, size.row)
    }

    fun tile(icon: Icon, name: String, state: String, active: Boolean, action: () -> Unit): View {
        val tile = line()
        tile.background = rounded(colors.group, Dim.GROUP_R)
        tile.setPadding(space, 0, space, 0)
        val disk = glyph(icon, if (active) colors.onAccent else colors.text, Dim.PLATE_GLYPH)
        disk.background = rounded(if (active) colors.accent else colors.fill, Dim.LOGO / 2)
        tile.addView(disk, px(Dim.LOGO), px(Dim.LOGO))
        val words = LinearLayout(context).apply {
            orientation = VERTICAL
            gravity = Gravity.CENTER_VERTICAL
            addView(label(name, Type.BODY, 600, colors.text), -1, -2)
            addView(label(state, Type.NOTE, 400, colors.text2), -1, -2)
        }
        tile.slot(words, space)
        tile.interactive("$name, $state")
        tile.setOnClickListener { action() }
        return tile
    }

    fun tiles(vararg views: View) {
        val band = line()
        for (view in views) band.slot(view, if (band.childCount == 0) 0 else space)
        addView(band, Line(-1, size.tiles).apply { topMargin = gap })
    }

    fun item(icon: Icon, name: String, note: String = "", more: Boolean = false,
             checked: Boolean? = null, action: (() -> Unit)? = null): View {
        val cell = line()
        cell.setPadding(pad, 0, pad, 0)
        cell.addView(glyph(icon, colors.text2, Dim.PLATE_GLYPH), px(Dim.GLYPH), -1)
        val words = LinearLayout(context).apply {
            orientation = VERTICAL
            gravity = Gravity.CENTER_VERTICAL
            addView(label(name, Type.BODY, 500, colors.text), -1, -2)
            if (note.isNotBlank()) addView(label(note, Type.NOTE, 400, colors.text2), -1, -2)
        }
        cell.slot(words, space)
        if (checked == true || more) cell.addView(
            glyph(if (more) Icon.CHEVRON_RIGHT else Icon.CHECK,
                if (more) colors.text2 else colors.accent, Dim.SEARCH_ICON), px(Dim.GLYPH), -1)
        if (action != null) {
            cell.interactive(if (note.isBlank()) name else "$name, $note")
            cell.tag = name
            if (checked != null) {
                cell.isSelected = checked
                if (checked) cell.background = rounded(tint(colors.accent))
            }
            cell.setOnClickListener { action() }
        }
        return cell
    }

    fun pair(left: View, right: View?): View {
        val row = line()
        row.slot(left)
        if (right != null) {
            row.addView(View(context).apply { setBackgroundColor(colors.line) },
                px(Dim.HAIRLINE).coerceAtLeast(1), px(Dim.SIDE_ICON))
            row.slot(right)
        }
        return row
    }

    fun group(vararg rows: View) {
        val group = LinearLayout(context).apply {
            orientation = VERTICAL
            background = rounded(colors.group, Dim.GROUP_R)
            gravity = Gravity.CENTER_VERTICAL
        }
        val stroke = px(Dim.HAIRLINE).coerceAtLeast(1)
        rows.forEachIndexed { i, view ->
            if (i > 0 && size.row - stroke >= size.hit) {
                group.addView(View(context).apply { setBackgroundColor(colors.line) },
                    Line(-1, stroke).apply { setMargins(pad, 0, pad, 0) })
                group.addView(view, -1, size.row - stroke)
            } else group.addView(view, -1, size.row)
        }
        addView(group, Line(-1, -2).apply { topMargin = gap })
    }

    fun footer(resume: () -> Unit, exit: () -> Unit) {
        addView(View(context), Line(-1, 0, 1f))
        val bar = line()
        val close = t("Đóng chương trình", "Close program")
        bar.slot(PushButton(context, t("Tiếp tục", "Resume"), PushButton.Kind.PRIMARY).apply {
            setOnClickListener { resume() }
        })
        bar.slot(PushButton(context, close, PushButton.Kind.DANGER).apply {
            setOnClickListener { exit() }
        }, space)
        addView(bar, Line(-1, size.row).apply { topMargin = gap })
    }
}
