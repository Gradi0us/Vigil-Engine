package com.vigil.engine.ui

import android.app.Activity
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.RectF
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import com.vigil.engine.Look
import com.vigil.engine.Wall
import com.vigil.engine.WallView
import com.vigil.engine.ui.glass.BackdropSource
import com.vigil.engine.ui.glass.GlassPane
import com.vigil.engine.ui.glass.GlassStyle
import com.vigil.engine.ui.kit.AppIcon
import com.vigil.engine.ui.kit.Icon
import com.vigil.engine.ui.kit.IconButton
import com.vigil.engine.ui.kit.PushButton
import com.vigil.engine.ui.kit.Sidebar
import com.vigil.engine.ui.kit.Toolbar
import com.vigil.engine.ui.kit.interactive
import com.vigil.engine.ui.kit.label
import com.vigil.engine.ui.shell.GuestCard
import com.vigil.engine.ui.shell.VigilApp
import com.vigil.engine.ui.shell.WindowHost
import com.vigil.engine.ui.shell.WindowManager
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui

/** Dùng chung Activity của bộ mẫu để giữ màn thử ngoài bản phát hành. */
internal class WindowLab(private val c: Activity, private val exit: () -> Unit) : FrameLayout(c) {
    private fun px(dp: Float) = Ui.px(c, dp)
    private val palette = Ui.colors(c)
    private val pad = px(Dim.ROW_PAD)
    private val wall = WallView(c)
    private var worker: Thread? = null
    private val source = BackdropSource(c).also {
        it.setBackgroundColor(palette.window)
        it.addView(wall, -1, -1)
        addView(it, -1, -1)
    }
    private val anchors = HashMap<String, View>()
    private val manager = WindowManager(this, source) { anchors[it]?.let(::bounds) }
    private val dock = GlassPane(c, GlassStyle.DOCK, source)
    private val row = LinearLayout(c)
    private val apps = listOf(
        Sample(AppIcon.Kind.LIBRARY, Look.t("Kho game", "Library"), 674, 244),
        Sample(AppIcon.Kind.SETTINGS, Look.t("Cài đặt", "Settings"), 700, 326),
        Sample(AppIcon.Kind.FILES, Look.t("Quản lý tệp", "File Manager"), 580, 228)
    )
    private val guest = label(c, Type.HEAD, 600).apply {
        text = Look.t("Cửa sổ Windows", "Windows window")
        gravity = Gravity.CENTER
        setBackgroundColor(palette.group)
        interactive(text.toString())
        setOnClickListener { manager.guestFront(bounds(this)) }
    }

    private fun bounds(v: View): RectF {
        val local = IntArray(2)
        val global = IntArray(2)
        getLocationInWindow(global)
        v.getLocationInWindow(local)
        val x = (local[0] - global[0]).toFloat()
        val y = (local[1] - global[1]).toFloat()
        return RectF(x, y, x + v.width, y + v.height)
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        worker = Thread {
            val thread = Thread.currentThread()
            val picture = Wall.make(800, 360) ?: return@Thread
            c.runOnUiThread {
                if (worker === thread && isAttachedToWindow) wall.picture = picture
            }
        }.also { it.start() }
    }

    override fun onDetachedFromWindow() {
        worker?.interrupt()
        worker = null
        wall.picture = null
        super.onDetachedFromWindow()
    }

    private fun icon(kind: AppIcon.Kind, title: String, action: () -> Unit): View {
        val cell = px(Dim.DOCK_CELL)
        val view = ImageView(c).apply {
            setImageBitmap(AppIcon.own(kind, px(Dim.DOCK_ICON), palette.dark))
            scaleType = ImageView.ScaleType.CENTER
            interactive(title)
            setOnClickListener { action() }
        }
        row.addView(view, cell, cell)
        return view
    }

    init {
        source.addView(guest, LayoutParams(px(Dim.SIDEBAR), px(Dim.HIT * 2), Gravity.END or Gravity.CENTER_VERTICAL))
        val bar = GlassPane(c, GlassStyle.MENU_BAR, source)
        val title = label(c, Type.BODY, 600).apply { gravity = Gravity.CENTER_VERTICAL }
        bar.addView(title, LayoutParams(-1, -1).apply { leftMargin = pad })
        addView(bar, -1, px(Dim.MENU_BAR))
        manager.onChange = {
            title.text = manager.front?.name ?: Look.t("Màn hình nền", "Desktop")
            for (app in apps) anchors[app.id]?.isSelected = manager.front === app
        }
        for (app in apps) {
            anchors[app.id] = icon(app.icon, app.name) {
                if (manager.front == app) manager.minimize(app.id) else manager.open(app)
            }
        }
        icon(AppIcon.Kind.WINDOWS, Look.t("Mọi cửa sổ", "All windows")) {
            val cards = if (guest.visibility == GONE || guest.width == 0) emptyList() else {
                val image = Bitmap.createBitmap(guest.width, guest.height, Bitmap.Config.ARGB_8888)
                guest.draw(Canvas(image))
                listOf(GuestCard(guest.text.toString(), bounds(guest), image,
                    { manager.guestFront(bounds(guest)) }, { guest.visibility = GONE }))
            }
            manager.overview(cards)
        }
        row.addView(IconButton(c, Icon.CLOSE, Look.t("Rời màn thử", "Exit lab")).apply {
            setOnClickListener { exit() }
        }, px(Dim.DOCK_CELL), px(Dim.DOCK_CELL))
        dock.addView(row)
        addView(dock, LayoutParams(-2, -2, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply {
            bottomMargin = pad / 2
        })
        for (app in apps) manager.open(app)
    }

    fun key(event: KeyEvent): Boolean {
        if (event.keyCode == KeyEvent.KEYCODE_BACK && event.action == KeyEvent.ACTION_DOWN) {
            if (!manager.back()) exit()
            return true
        }
        return manager.key(event)
    }

    private inner class Sample(
        override val icon: AppIcon.Kind, override val name: String,
        override val width: Int, override val height: Int
    ) : VigilApp {
        override val id = "lab.${icon.name}"
        override fun view(host: WindowHost): View {
            val line = LinearLayout(c)
            val sidebar = Sidebar(c).apply {
                background = null
                items = listOf(
                    Sidebar.Item("all", Icon.FOLDER, palette.accent, Look.t("Tất cả", "All")),
                    Sidebar.Item("disk", Icon.DISK, palette.green, Look.t("Trên máy", "On device")),
                    Sidebar.Item("usb", Icon.USB, palette.yellow, Look.t("Ổ rời", "External"))
                )
                selected = "all"
            }
            val side = ScrollView(c).apply { addView(sidebar, -1, -2) }
            line.addView(side, LinearLayout.LayoutParams(px(Dim.SIDEBAR), -1).apply {
                topMargin = host.sidebarInset()
            })
            val main = LinearLayout(c).apply {
                orientation = LinearLayout.VERTICAL
                setBackgroundColor(palette.window)
            }
            val toolbar = Toolbar(c).apply { title = name }
            main.addView(toolbar, -1, px(Dim.TITLE))
            sidebar.onSelect = { key ->
                toolbar.title = sidebar.items.first { it.id == key }.title
                host.title(toolbar.title)
            }
            val body = LinearLayout(c).apply {
                orientation = LinearLayout.VERTICAL
                gravity = Gravity.CENTER_HORIZONTAL
                setPadding(pad, pad, pad, pad)
            }
            body.addView(ImageView(c).apply {
                setImageBitmap(AppIcon.own(icon, px(Dim.DOCK_CELL), palette.dark))
            }, px(Dim.DOCK_CELL), px(Dim.DOCK_CELL))
            body.addView(PushButton(c, Look.t("Mở tấm", "Show sheet")).apply {
                setOnClickListener {
                    host.sheet(label(c).apply { text = List(18) { name }.joinToString("\n") })
                }
            })
            main.addView(ScrollView(c).apply { addView(body, -1, -2) }, -1, -1)
            line.addView(main, LinearLayout.LayoutParams(0, -1, 1f))
            return line
        }
    }
}
