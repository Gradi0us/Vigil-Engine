package com.vigil.engine.ui.shell

import com.vigil.engine.*
import android.content.*
import android.view.Gravity
import android.view.View
import android.widget.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.glass.*
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.*
import android.graphics.Canvas
import android.graphics.Paint
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.os.BatteryManager
import android.view.MotionEvent
import android.widget.LinearLayout.LayoutParams as Line
import java.text.SimpleDateFormat

internal class MenuBar(private val a: DesktopActivity, private val apps: AppRegistry) : FrameLayout(a) {
    private val rail = KitLine(a)
    private val band = MenuBand(a, rail) { item, color ->
        when (item) {
            is TextView -> item.setTextColor(color)
            is ImageView -> item.imageTintList = android.content.res.ColorStateList.valueOf(color)
            is Status -> { item.pen.color = color; item.invalidate() }
        }
    }
    private val buttons = ArrayList<View>()
    private val groups = ArrayList<() -> List<MenuItem>>()
    private lateinit var title: TextView
    private lateinit var clock: TextView
    private lateinit var battery: Status
    private lateinit var wifi: Status
    private var selected = -1
    private var listening = false
    private val wm get() = apps.wm
    private val guests get() = a.guests
    private val file get() = t("Tệp", "File")
    private val edit get() = t("Sửa", "Edit")
    private val view get() = t("Xem", "View")
    private val window get() = t("Cửa sổ", "Window")
    private val help get() = t("Trợ giúp", "Help")
    private val all get() = t("Mọi cửa sổ", "All windows")
    private val col get() = Ui.colors(a)
    private val system = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) { tick() }
    }

    init {
        clipChildren = false
        clipToPadding = false
        val glass = GlassPane(a, GlassStyle.MENU_BAR, a.paper.behind)
        glass.samples = GlassSamples(a.paper.behind, 256, 7) { samples ->
            band.update(samples)
        }
        addView(glass, -1, px(Dim.MENU_BAR))
        addView(band, -1, px(Dim.MENU_BAR))
        rail.setPadding(px(10), 0, px(10), 0)
        addView(rail, -1, -1)
        rebuild()
    }
    fun insets(safe: SafeArea) {
        rail.setPadding(safe.barLeft, 0, safe.barRight, 0)
        val lp = layoutParams as LayoutParams
        lp.topMargin = safe.barTop
        layoutParams = lp
        refresh()
    }
    private inner class Status(private val icon: Icon) : View(a) {
        val pen = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = col.text
            style = Paint.Style.STROKE
            strokeWidth = Ui.dp(a, 1.5f)
            strokeCap = Paint.Cap.ROUND
        }
        var level = 0f
        override fun onDraw(canvas: Canvas) {
            val x = width / 2f
            val y = Ui.dp(a, Dim.MENU_BAR) / 2f
            val d = resources.displayMetrics.density
            icon.draw(canvas, x, y, 20*d, pen.color)
            if (icon == Icon.BATTERY) {
                pen.style = Paint.Style.FILL
                canvas.drawRect(x-6*d, y-2*d, x+(-6+10*level)*d, y+2*d, pen)
            }
        }
    }
    private fun word(s: String, weight: Int = 500) = label(a, Type.SECTION, weight).apply {
        text = s
        gravity = Gravity.CENTER
        setSingleLine()
        ellipsize = android.text.TextUtils.TruncateAt.END
        setPadding(px(Dim.HIT / 4), 0, px(Dim.HIT / 4), px(Dim.MENU_BAR_HIT - Dim.MENU_BAR))
    }
    private fun menu(button: View, name: String, rows: () -> List<MenuItem>) {
        buttons.add(button)
        groups.add(rows)
        button.interactive(name)
        button.setOnClickListener { apps.popup(it, rows()) }
        rail.addView(button, Line(if (button is ImageView) px(Dim.HIT) else -2, px(Dim.HIT)))
    }
    fun rebuild() {
        band.reset()
        rail.removeAllViews()
        buttons.clear()
        groups.clear()
        selected = -1
        val mark = ImageView(a).apply {
            setImageResource(R.drawable.ic_vigil_mark)
            imageTintList = android.content.res.ColorStateList.valueOf(col.text)
            scaleType = ImageView.ScaleType.FIT_CENTER
            val pad = px((Dim.HIT - 20) / 2)
            setPadding(pad, px(4), pad, px(16))
        }
        menu(mark, "Vigil", ::systemItems)
        title = word("Vigil", 600).apply { maxWidth = px(140) }
        menu(title, "Vigil", ::application)
        for (name in listOf(file, edit, view, window, help)) {
            menu(word(name), name) { entries(name) }
        }
        rail.addView(Space(a), Line(0, 1, 1f))
        fun status(icon: Icon, name: String, act: ((View) -> Unit)? = null) = Status(icon).also {
            it.contentDescription = name
            if (act != null) { it.interactive(name); it.setOnClickListener(act) }
            rail.addView(it, px(Dim.HIT), px(Dim.HIT))
        }
        status(Icon.KEYBOARD, t("Bàn phím", "Keyboard")) { apps.keyboard() }
        wifi = status(Icon.WIFI, t("Wi-Fi đang kết nối", "Wi-Fi connected"))
        battery = status(Icon.BATTERY, t("Pin", "Battery"))
        status(Icon.SEARCH, t("Tìm", "Search")) { apps.search() }
        status(Icon.CONTROL_CENTER, t("Trung tâm điều khiển", "Control Center")) { apps.controls(it) }
        clock = word("", 600)
        rail.addView(clock, -2, px(Dim.HIT))
        if (listening) tick()
        refresh()
    }
    fun refresh() {
        val name = apps.front?.name ?: guests.front?.title?.ifEmpty { "Windows" } ?: "Vigil"
        if (title.text.toString() != name) title.text = name
        title.contentDescription = name
        val cover = apps.front == null && !apps.dock.pinned && guests.wins.any {
            !it.small && guests.area(it).top < apps.safe.barTop + px(Dim.MENU_BAR) && it.r - it.l > a.wide / 2
        }
        visibility = if (cover) INVISIBLE else VISIBLE
    }
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        super.onLayout(changed, l, t, r, b)
        band.arrange()
    }
    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        // Chừa đủ chỗ cho đồng hồ ngay cả khi tên cửa sổ Windows rất dài.
        val available = MeasureSpec.getSize(widthMeasureSpec) - rail.paddingLeft - rail.paddingRight
        val free = MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED)
        val row = MeasureSpec.makeMeasureSpec(px(Dim.HIT), MeasureSpec.EXACTLY)
        var used = 0
        for (i in 0 until rail.childCount) {
            val item = rail.getChildAt(i)
            if (item === title || item.visibility == GONE) continue
            val fixed = item.layoutParams.width
            if (fixed >= 0) used += fixed
            else {
                item.measure(free, row)
                used += item.measuredWidth
            }
        }
        val limit = (available - used).coerceIn(px(Dim.HIT), px(140))
        if (title.maxWidth != limit) title.maxWidth = limit
        super.onMeasure(widthMeasureSpec, heightMeasureSpec)
    }
    private fun systemItems() = buildList {
        add(MenuItem(t("Về máy này", "About this PC"), Icon.INFO) { apps.about() })
        add(MenuItem(t("Cài đặt", "Settings"), Icon.GEAR) { apps.open("settings") })
        add(MenuItem(t("Ứng dụng", "Apps"), Icon.GRID) { apps.open("start") })
        if (guests.wins.isNotEmpty()) add(MenuItem(t("Buộc thoát", "Force quit"), children =
            guests.wins.map { w -> MenuItem(w.title) { guests.force(w) } }))
        add(MenuItem(t("Khởi động lại PC", "Restart PC"), Icon.RESTART) { apps.power(true) })
        add(MenuItem(t("Tắt PC", "Shut down PC"), Icon.POWER) { apps.power(false) })
    }
    private fun application(): List<MenuItem> {
        val app = apps.front ?: return guests.front?.let(guests::menu) ?: systemItems()
        return buildList {
            app.menus().filter { it.title !in listOf(file, edit, view, window, help) }.forEach {
                if (it.items.isNotEmpty()) add(MenuItem(it.title, children = it.items))
            }
            add(MenuItem(t("Thu nhỏ", "Minimize"), shortcut = "Ctrl+M") { wm.minimize(app.id) })
            add(MenuItem(t("Đóng", "Close"), shortcut = "Ctrl+W") { wm.close(app.id) })
        }
    }
    fun windowItems() = entries(window)
    private fun entries(key: String) = buildList<MenuItem> {
        apps.front?.menus()?.filter { it.title == key }?.forEach { addAll(it.items) }
        when (key) {
            file -> {
                add(MenuItem(t("Quản lý tệp", "File Manager"), Icon.FOLDER) { apps.open("files") })
                add(MenuItem(t("Kho game", "Game library"), Icon.GAMEPAD) { apps.open("library") })
                add(MenuItem(t("Xuất save", "Export saves")) { a.shelf.library.storage(false) })
                add(MenuItem(t("Nhập save", "Import saves")) { a.shelf.library.storage(true) })
                if (apps.hasHost) for (page in listOf("library", "settings")) {
                    val name = if (page == "library") t("Kho game của ứng dụng chủ", "Host library") else t("Cài đặt ứng dụng chủ", "Host settings")
                    add(MenuItem(name) { apps.host(page) })
                }
            }
            edit -> {
                val input = a.currentFocus as? EditText
                if (input != null) {
                    add(MenuItem(t("Chọn tất cả", "Select all")) { input.selectAll() })
                    add(MenuItem(t("Dán", "Paste")) { input.onTextContextMenuItem(android.R.id.paste) })
                }
                add(MenuItem(t("Tìm kiếm", "Search"), Icon.SEARCH) { apps.search() })
                add(MenuItem(t("Chỉnh cài đặt", "Edit settings"), Icon.GEAR) { apps.open("settings") })
            }
            view -> {
                add(MenuItem(t("Làm mới", "Refresh"), Icon.RESTART) { a.shelf.reload() })
                add(MenuItem(t("Tiện ích", "Widgets"), children = a.paper.widgetItems()))
                val hide = Ui.dockHide(a)
                add(MenuItem(t("Tự ẩn Dock", "Hide Dock automatically"), checked = hide) {
                    Store.prefs(a).edit().putBoolean(Ui.DOCK_HIDE, !hide).apply()
                })
            }
            window -> {
                if (wm.list.isNotEmpty() || guests.wins.isNotEmpty()) add(MenuItem(all, Icon.WINDOWS) { apps.overview() })
                wm.list.forEach { app -> add(MenuItem(wm.title(app.id) ?: app.name, checked = app == apps.front) { wm.restore(app.id) }) }
                guests.wins.forEach { w -> add(MenuItem(w.title, checked = w.active && apps.front == null) { guests.raise(w) }) }
                if (isEmpty()) add(MenuItem(t("Mở Kho game", "Open game library")) { apps.open("library") })
            }
            help -> {
                add(MenuItem(t("Cách dùng", "Quick guide"), Icon.INFO) {
                    GlassDialog(a).setTitle(t("Cách dùng", "Quick guide")).setMessage(t(
                        "Chạm game để chơi. Giữ để quản lý hoặc ghim. Kéo biểu tượng trên Dock để đổi vị trí.\nCtrl+W đóng · Ctrl+M thu nhỏ · Ctrl+Tab đổi cửa sổ",
                        "Tap a game to play. Hold to manage or pin it. Drag Dock icons to reorder.\nCtrl+W closes · Ctrl+M minimizes · Ctrl+Tab switches windows"))
                        .setPositiveButton(t("Đóng", "Close"), null).show()
                })
                add(MenuItem(t("Về máy này", "About this PC")) { apps.about() })
            }
        }
    }

    private fun resetButton(index: Int) {
        buttons[index].setOnTouchListener(null)
        buttons[index].setOnClickListener { apps.popup(it, groups[index]()) }
    }
    // Giữ nguyên tọa độ màn hình để MenuPopup xử lý kéo dọc và cuộn sát mép.
    override fun dispatchTouchEvent(e: MotionEvent): Boolean {
        val action = e.actionMasked
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_MOVE && selected >= 0) {
            if (e.y <= px(Dim.MENU_BAR_HIT)) {
                var hit = -1
                for (i in buttons.indices) if (e.x >= buttons[i].left && e.x < buttons[i].right) { hit = i; break }
                if (hit >= 0 && hit != selected) {
                    if (selected >= 0) { send(e, MotionEvent.ACTION_CANCEL); resetButton(selected) }
                    selected = hit
                    val popup = MenuPopup(a, groups[hit](), apps.behind)
                    apps.track(popup)
                    popup.bind(buttons[hit])
                    send(e, MotionEvent.ACTION_DOWN)
                    return true
                }
            }
        }
        if (selected < 0) return super.dispatchTouchEvent(e)
        send(e, e.action)
        if (action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_UP) {
            resetButton(selected)
            selected = -1
        }
        return true
    }
    private fun send(e: MotionEvent, action: Int) {
        val old = e.action
        e.action = action
        buttons[selected].dispatchTouchEvent(e)
        e.action = old
    }

    private fun tick() {
        val locale = Look.locale()
        val now = java.util.Date()
        fun day(pattern: String) = SimpleDateFormat(android.text.format.DateFormat.getBestDateTimePattern(locale, pattern), locale).format(now)
        val time = android.text.format.DateFormat.getTimeFormat(a).format(now)
        clock.text = if (resources.configuration.screenWidthDp < 710) time else day("EEEdMMM") + " " + time
        val pct = a.getSystemService(BatteryManager::class.java).getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY)
        battery.visibility = if (pct in 0..100) VISIBLE else GONE
        battery.level = pct / 100f
        battery.contentDescription = t("Pin $pct%", "Battery $pct%")
        battery.invalidate()
        val cm = a.getSystemService(ConnectivityManager::class.java)
        wifi.visibility = if (cm.getNetworkCapabilities(cm.activeNetwork)?.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) == true) VISIBLE else GONE
    }
    fun resume() {
        if (!listening) {
            listening = true
            a.registerReceiver(system, IntentFilter(Intent.ACTION_TIME_TICK).apply {
                addAction(Intent.ACTION_TIME_CHANGED)
                addAction(Intent.ACTION_TIMEZONE_CHANGED)
                addAction(Intent.ACTION_BATTERY_CHANGED)
            })
        }
        tick()
    }
    fun pause() {
        if (selected >= 0) { resetButton(selected); selected = -1 }
        if (listening) a.unregisterReceiver(system)
        listening = false
    }
    override fun onDetachedFromWindow() { pause(); super.onDetachedFromWindow() }
}
