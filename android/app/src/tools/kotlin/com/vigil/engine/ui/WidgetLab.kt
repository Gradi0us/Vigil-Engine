package com.vigil.engine.ui

import android.app.Activity
import android.view.Gravity
import android.widget.FrameLayout
import android.widget.LinearLayout
import com.vigil.engine.Look.t
import com.vigil.engine.Wall
import com.vigil.engine.WallView
import com.vigil.engine.ui.glass.BackdropSource
import com.vigil.engine.ui.glass.GlassPane
import com.vigil.engine.ui.glass.GlassStyle
import com.vigil.engine.ui.kit.Icon
import com.vigil.engine.ui.kit.IconButton
import com.vigil.engine.ui.kit.label
import com.vigil.engine.ui.shell.WidgetData
import com.vigil.engine.ui.shell.Widgets
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui

/** Nhận cùng nguồn game với Desktop, thử được cả khi chưa thêm game. */
internal class WidgetLab(
    private val c: Activity, onAdd: () -> Unit, exit: () -> Unit,
    read: () -> WidgetData = { WidgetData.read(c) }
) : FrameLayout(c) {
    private val wall = WallView(c)
    private val source = BackdropSource(c)
    private var worker: Thread? = null
    private val widgets = Widgets(c, source, onAdd, read = read)
    private fun px(v: Float) = Ui.px(c, v)

    init {
        source.setBackgroundColor(Ui.colors(c).window)
        source.addView(wall, -1, -1)
        addView(source, -1, -1)
        addView(widgets, -1, -1)
        val bar = GlassPane(c, GlassStyle.MENU_BAR, source)
        val title = label(c, Type.BODY, 600).apply {
            text = t("Tiện ích", "Widgets")
            gravity = Gravity.CENTER_VERTICAL
        }
        bar.addView(title, -1, -1)
        addView(bar, -1, px(Dim.MENU_BAR))
        val dock = GlassPane(c, GlassStyle.DOCK, source)
        val row = LinearLayout(c)
        val size = px(Dim.DOCK_CELL)
        row.addView(IconButton(c, Icon.GRID, t("Chọn tiện ích", "Choose widgets")).apply {
            setOnClickListener { widgets.showMenu(it) }
        }, size, size)
        row.addView(IconButton(c, Icon.CLOSE, t("Thoát", "Exit")).apply {
            setOnClickListener { exit() }
        }, size, size)
        dock.addView(row)
        addView(dock, LayoutParams(-2, -2, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL))
        widgets.setLimits(dockHeight = size)
        widgets.onSafeArea = { safe ->
            title.setPadding(safe.barLeft, 0, safe.barRight, 0)
            bar.layoutParams = (bar.layoutParams as LayoutParams).apply { height = px(Dim.MENU_BAR) + safe.barTop }
            bar.setPadding(0, safe.barTop, 0, 0)
            dock.layoutParams = (dock.layoutParams as LayoutParams).apply { bottomMargin = safe.dockBottom }
        }
    }

    fun refresh() = widgets.refresh()

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        worker = Thread {
            val job = Thread.currentThread()
            val picture = Wall.make(800, 360) ?: return@Thread
            c.runOnUiThread { if (worker === job && isAttachedToWindow) wall.picture = picture }
        }.also { it.start() }
    }

    override fun onDetachedFromWindow() {
        worker?.interrupt()
        worker = null
        wall.picture = null
        super.onDetachedFromWindow()
    }
}
