package com.vigil.engine.ui

import android.app.Activity
import android.content.Context
import android.content.ContextWrapper
import android.content.SharedPreferences
import android.graphics.Canvas
import android.os.Bundle
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.GridLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import com.vigil.engine.Look
import com.vigil.engine.ui.glass.BackdropSource
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.Accent
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui

/** Chỉ đổi giá trị đọc được trong trang mẫu, không ghi sở thích vào máy. */
class KitGallery : Activity() {
    private lateinit var preview: Context
    private lateinit var host: FrameLayout
    private lateinit var source: BackdropSource
    private lateinit var scroll: ScrollView
    private lateinit var samples: KitLine
    private var lab: WindowLab? = null
    private var dark = false
    private var accent = Accent.BLUE
    private var vi = true
    private var state = 0
    private fun t(vi: String, en: String) = Look.t(vi, en)
    private fun px(dp: Number) = Ui.px(this, dp)
    private val pad get() = px(Dim.ROW_PAD)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        dark = Ui.dark(this)
        accent = Ui.accent(this)
        Look.initLanguage(this)
        vi = Look.vi()
        preview = object : ContextWrapper(this) {
            private val preferences = HashMap<String, SharedPreferences>()
            override fun getSharedPreferences(name: String, mode: Int): SharedPreferences {
                preferences[name]?.let { return it }
                val original = super.getSharedPreferences(name, mode)
                return object : SharedPreferences by original {
                    override fun getString(key: String, defValue: String?): String? = when (key) {
                        Ui.MODE -> if (dark) "dark" else "light"
                        Ui.ACCENT -> accent.key
                        "language" -> if (vi) "vi" else "en"
                        else -> original.getString(key, defValue)
                    }
                }.also { preferences[name] = it }
            }
        }
        if (intent.getBooleanExtra("windowLab", false)) openWindows() else render()
    }
    private fun openWindows() {
        lab = WindowLab(this) {
            lab = null
            render()
        }.also { setContentView(it) }
    }

    override fun dispatchKeyEvent(event: android.view.KeyEvent): Boolean =
        lab?.key(event) == true || super.dispatchKeyEvent(event)
    override fun onResume() { super.onResume(); Look.initLanguage(preview) }
    override fun onPause() { Look.initLanguage(this); super.onPause() }

    private fun button(vi: String, en: String, run: () -> Unit) =
        PushButton(preview, t(vi, en)).apply { setOnClickListener { run() } }

    private fun render() {
        val oldY = if (::scroll.isInitialized) scroll.scrollY else 0
        Look.initLanguage(preview)
        val c = preview
        val col = Ui.colors(c)
        host = FrameLayout(c)
        source = BackdropSource(c)
        host.addView(source, MATCH, MATCH)
        val page = LinearLayout(c).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(col.window)
        }
        source.addView(page, MATCH, MATCH)
        val controls = KitLine(c)
        controls.setPadding(pad, 0, pad, 0)
        controls.addView(label(c, Type.HEAD, 600).apply {
            text = t("Bộ điều khiển", "Controls")
        }, LinearLayout.LayoutParams(0, WRAP, 1f))
        controls.addView(button(if (dark) "Sáng" else "Tối", if (dark) "Light" else "Dark") {
            dark = !dark
            render()
        })
        controls.addView(button(accent.vi, accent.en) {
            accent = Accent.entries[(accent.ordinal + 1) % Accent.entries.size]
            render()
        })
        controls.addView(button("English", "Tiếng Việt") { vi = !vi; render() })
        val states = listOf(t("Thường", "Normal"), t("Rê chuột", "Hover"), t("Bấm", "Pressed"), t("Khóa", "Disabled"))
        controls.addView(PopButton(c, states).apply {
            index = state
            onChange = { state = it; render() }
        })
        page.addView(controls, MATCH, WRAP)
        scroll = ScrollView(c)
        page.addView(scroll, LinearLayout.LayoutParams(MATCH, 0, 1f))
        samples = KitLine(c).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, 0, pad, pad)
        }
        scroll.addView(samples, MATCH, WRAP)
        samples.addView(button("Thử cửa sổ", "Window Lab", ::openWindows))
        navigation()
        inputs()
        dialogs()
        artwork()
        if (state == 3) samples.isEnabled = false
        else if (state > 0) previewState(samples)
        scroll.addOnLayoutChangeListener(object : View.OnLayoutChangeListener {
            override fun onLayoutChange(v: View, l: Int, t: Int, r: Int, b: Int, ol: Int, ot: Int, or: Int, ob: Int) {
                v.removeOnLayoutChangeListener(this)
                v.scrollTo(0, oldY)
            }
        })
        setContentView(host)
    }

    private fun previewState(view: View) {
        if (view.isClickable && view.isEnabled) {
            view.isHovered = state == 1
            view.isPressed = state == 2
        }
        if (view is ViewGroup) for (i in 0 until view.childCount) previewState(view.getChildAt(i))
    }
    private fun group(vi: String, en: String) = Group(preview).also {
        it.header = t(vi, en)
        samples.addView(it, LinearLayout.LayoutParams(MATCH, WRAP).apply {
            topMargin = px(Dim.GROUP_GAP)
        })
    }
    private fun row(group: Group, name: String, control: View, symbol: Icon? = null) =
        Row(preview).also {
            it.title = name
            it.icon = symbol
            it.right = control
            group.add(it)
        }
    private fun notice(text: String) {
        Notice(preview, text, t("Vuốt sang phải để bỏ.", "Swipe right to dismiss."), source).show(host)
    }
    private fun navigation() {
        val c = preview
        val col = Ui.colors(c)
        val items = listOf(
            Sidebar.Item("games", Icon.GAMEPAD, col.accent, t("Kho game", "Library"), "12"),
            Sidebar.Item("files", Icon.FOLDER, col.green, t("Tệp", "Files")),
            Sidebar.Item("settings", Icon.GEAR, col.text2, t("Cài đặt", "Settings"))
        )
        val bar = Toolbar(c)
        val sidebar = Sidebar(c)
        var i = 0
        fun select(n: Int) {
            i = (n + items.size) % items.size
            sidebar.selected = items[i].id
            bar.title = items[i].title
        }
        bar.back = { select(i - 1) }
        bar.forward = { select(i + 1) }
        bar.subtitle = t("Dùng Tab để thử tiêu điểm", "Use Tab to test focus")
        bar.addRight(IconButton(c, Icon.BELL, t("Thông báo", "Notifications")).apply {
            setOnClickListener { notice(bar.title) }
        })
        samples.addView(bar, MATCH, WRAP)
        sidebar.items = items
        sidebar.onSelect = { id -> select(items.indexOfFirst { it.id == id }) }
        select(0)
        val pane = KitLine(c)
        pane.addView(sidebar, px(Dim.SIDEBAR), WRAP)
        val area = KitLine(c).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, 0, 0, 0)
        }
        val status = label(c, Type.NOTE, 400, col.text2)
        area.addView(SearchField(c, t("Tìm trong kho", "Search library")).apply {
            onQuery = { status.text = it }
        }, MATCH, WRAP)
        area.addView(status)
        area.addView(Check(c, t("Cửa sổ ở trước", "Active window")).apply {
            checked = true
            onChange = { sidebar.active = it }
        })
        area.addView(Check(c, t("Biểu tượng nét", "Plain icons")).apply {
            checked = sidebar.plain
            onChange = { sidebar.plain = it }
        })
        pane.addView(area, LinearLayout.LayoutParams(0, WRAP, 1f))
        samples.addView(pane, MATCH, WRAP)
    }

    private fun inputs() {
        val c = preview
        val block = group("Hiển thị và âm thanh", "Display and sound")
        val toggle = Toggle(c).apply { checked = true }
        val main = row(block, t("Tự điều chỉnh độ sáng theo ánh sáng xung quanh khi dùng pin",
            "Automatically adjust display brightness to ambient light while on battery power"), toggle, Icon.SUN)
        main.note = t("Tắt tùy chọn này để ẩn thanh độ sáng bên dưới.", "Turn this off to hide the brightness slider below.")
        main.info = { notice(main.title) }
        val slider = Slider(c).apply { value = .65f }
        val light = row(block, t("Độ sáng", "Brightness"), slider, Icon.BRIGHTNESS)
        toggle.onChange = { block.show(light, it) }
        row(block, t("Âm lượng", "Volume"), Slider(c).apply { steps = 8; value = .375f }, Icon.SPEAKER)
        val modes = listOf(t("Nhỏ", "Small"), t("Vừa", "Medium"), t("Lớn", "Large"))
        val pop = PopButton(c, modes).apply { index = 1 }
        val segment = Segmented(c, modes).apply { index = 1 }
        pop.onChange = { segment.index = it }
        segment.onChange = { pop.index = it }
        row(block, t("Cỡ chữ", "Text size"), pop)
        row(block, t("Cỡ đang chọn", "Selected size"), segment)
        row(block, t("Bật bộ lọc màu", "Use color filters"), Toggle(c), Icon.PALETTE)
        row(block, t("Số cửa sổ", "Window count"), Stepper(c).apply { min = 1; max = 8; value = 3 })
        val choices = KitLine(c)
        val first = Radio(c, t("Sáng", "Light")).apply { checked = true }
        val second = Radio(c, t("Tối", "Dark"))
        first.onChange = { second.checked = false }
        second.onChange = { first.checked = false }
        choices.addView(first)
        choices.addView(second)
        row(block, t("Chọn một", "Single choice"), choices)
        val ring = Progress(c, true).apply { value = slider.value }
        val line = Progress(c).apply { value = slider.value }
        slider.onChange = { ring.value = it; line.value = it }
        slider.onDone = { light.note = "${(it * 100).toInt()}%" }
        row(block, t("Tiến độ", "Progress"), line)
        row(block, t("Tiến độ dạng vòng", "Circular progress"), ring)
        row(block, t("Đang khóa", "Unavailable"), Toggle(c).apply { isEnabled = false })
    }

    private fun dialogs() {
        val c = preview
        val block = group("Bảng và thông báo", "Panels and notifications")
        val menu = PushButton(c, t("Tác vụ", "Actions"))
        val sub = (1..18).map { n ->
            val title = t("Thư mục", "Folder") + " " + n
            MenuPopup.Item(title, checked = n == 2) { notice(title) }
        }
        MenuPopup(c, listOf(
            MenuPopup.Item(t("Mở", "Open"), Icon.PLAY, shortcut = "Ctrl+O") { notice(t("Đã mở", "Opened")) },
            MenuPopup.Item(t("Chuyển tới", "Move to"), Icon.FOLDER, children = sub),
            MenuPopup.Item.separator,
            MenuPopup.Item(t("Đã ghim", "Pinned"), checked = true) { notice(t("Bỏ ghim", "Unpinned")) },
            MenuPopup.Item(t("Xóa", "Delete"), Icon.TRASH, enabled = false)
        ), source).bind(menu)
        row(block, t("Giữ rồi kéo để chọn", "Hold and drag to select"), menu)
        row(block, t("Bảng tùy chọn", "Options sheet"), PushButton(c, t("Mở bảng", "Open sheet"), PushButton.Kind.PRIMARY).apply {
            setOnClickListener {
                val setting = Check(c, t("Hiện tên tệp", "Show file names"))
                Sheet(c, t("Tùy chọn", "Options"), setting).apply {
                    onConfirm = { notice(if (setting.checked) t("Đã hiện tên", "Names shown") else t("Đã ẩn tên", "Names hidden")) }
                }.show(host)
            }
        })
        row(block, t("Hộp cảnh báo", "Alert"), PushButton(c, t("Xóa", "Delete"), PushButton.Kind.DANGER).apply {
            setOnClickListener {
                Alert(c, t("Xóa bản sao?", "Delete copy?"), t("Bản gốc vẫn được giữ lại.", "The original will be preserved."),
                    t("Xóa", "Delete"), danger = true).apply {
                    onConfirm = { notice(t("Đã xác nhận", "Confirmed")) }
                }.show(host)
            }
        })
        row(block, t("Thông báo", "Notification"), button("Hiện", "Show") {
            notice(t("Đã tải xong", "Download complete"))
        }).onClick = { notice(t("Đã chọn hàng", "Row selected")) }
    }

    private fun artwork() {
        val c = preview
        val col = Ui.colors(c)
        samples.addView(label(c, Type.HEAD, 600).apply {
            text = t("Biểu tượng", "Icons")
            setPadding(pad, pad, pad, pad)
        })
        val grid = GridLayout(c).apply { columnCount = 11 }
        for (icon in Icon.entries) {
            val symbol = object : View(c) {
                private val size = Ui.dp(c, Dim.SIDE_ICON)
                override fun onDraw(canvas: Canvas) {
                    icon.draw(canvas, width / 2f, height / 2f, size, col.text, .6f)
                }
            }
            grid.addView(symbol, px(Dim.HIT), px(Dim.HIT))
        }
        samples.addView(grid, WRAP, WRAP)
        for (side in listOf(Dim.DOCK_ICON, 128f)) {
            val apps = GridLayout(c).apply { columnCount = if (side > Dim.DOCK_ICON) 3 else 7 }
            for (kind in AppIcon.Kind.entries) {
                val image = ImageView(c)
                image.setImageBitmap(AppIcon.own(kind, px(side), dark))
                image.setPadding(pad/2, pad/2, pad/2, pad/2)
                apps.addView(image)
            }
            if (side == Dim.DOCK_ICON) {
                val sample = AppIcon.own(AppIcon.Kind.LIBRARY, px(side), dark)
                apps.addView(ImageView(c).apply { setImageBitmap(AppIcon.plate(sample, px(side), dark)) })
            }
            samples.addView(apps, WRAP, WRAP)
        }
    }
}
