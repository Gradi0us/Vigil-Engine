package com.vigil.engine.ui.apps

import com.vigil.engine.*
import com.vigil.engine.ui.kit.Toolbar
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.*
import com.vigil.engine.ui.shell.*
import java.io.File
import android.graphics.drawable.ColorDrawable
import android.text.TextUtils
import android.widget.LinearLayout.LayoutParams as Line

internal abstract class DesktopApp(
    val a: DesktopActivity, final override val id: String, final override val icon: AppIcon.Kind,
    final override val width: Int, final override val height: Int
) : VigilApp {
    val shelf get() = a.shelf
    val apps get() = a.apps
    lateinit var host: WindowHost
    lateinit var side: Sidebar
    lateinit var tools: Toolbar
    lateinit var body: FrameLayout
    private var root: LinearLayout? = null
    val alive get() = root != null
    val palette get() = Ui.colors(a)
    fun dp(n: Number) = Ui.px(a, n)
    open val detail get() = ""
    open val list: AbsListView? get() = null
    open fun refresh() {}
    open fun release() { body.removeAllViews() }

    override fun view(host: WindowHost): View {
        this.host = host
        return LinearLayout(a).also { root = it; rebuild() }
    }

    fun rebuild() {
        val frame = root ?: return
        frame.removeAllViews()
        side = Sidebar(a).apply {
            setSurface(null)
            setPadding(px(Dim.GAP), px(Dim.SIDE_INSET), px(Dim.GAP), 0)
        }
        val scroll = sidebarScroll(side)
        frame.addView(scroll, Line(dp(Dim.SIDEBAR), -1).apply { topMargin = host.sidebarInset() })
        val column = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(palette.window)
        }
        tools = Toolbar(a).apply {
            title = name
            setPadding(dp(Dim.LIGHT_GAP), 0, dp(Dim.LIGHT_GAP), 0)
        }
        body = FrameLayout(a)
        column.addView(tools, -1, dp(Dim.TITLE))
        column.addView(View(a).apply { setBackgroundColor(palette.line) }, -1, maxOf(1, dp(Dim.HAIRLINE)))
        column.addView(body, Line(-1, 0, 1f))
        frame.addView(column, Line(0, -1, 1f))
        build()
        frame.removeOnLayoutChangeListener(resize)
        frame.addOnLayoutChangeListener(resize)
    }
    private val resize = View.OnLayoutChangeListener { v, _, _, _, _, _, _, _, _ ->
        val rail = v as LinearLayout
        val panel = rail.getChildAt(0)
        panel.visibility = if (rail.width < dp(Dim.SIDEBAR + 300)) View.GONE else View.VISIBLE
        tools.setPadding(if (panel.visibility == View.GONE) dp(84) else dp(Dim.LIGHT_GAP), 0, dp(Dim.LIGHT_GAP), 0)
    }
    abstract fun build()
    override fun closed() {
        root?.removeOnLayoutChangeListener(resize)
        root = null
        release()
    }
    fun capture(): ScrollMark? {
        val v = list ?: return null
        val path = when (val item = v.topItem()) {
            is File -> item.path
            is Program -> item.exe.path
            else -> null
        }
        return ScrollMark.capture(v, path)
    }
    fun restore(v: AbsListView, paths: List<String>, mark: ScrollMark?) {
        if (paths.isEmpty()) return
        val place = shelf.place
        val saved = if (place.page == id) place.mark else null
        (saved ?: mark)?.restore(v, paths, place.selected)
        if (saved != null) place.mark = null
        else if (mark == null && place.selected in paths) v.setSelection(paths.indexOf(place.selected))
    }
    fun action(icon: Icon, title: String, click: () -> Unit) =
        IconButton(a, icon, title).apply { tint = palette.text; setOnClickListener { click() } }
    fun message(s: String) = label(a, Type.BODY, 400, palette.text2).apply {
        text = s
        gravity = Gravity.CENTER
        setPadding(dp(12), 0, dp(12), 0)
    }
    override fun shown() { if (alive) side.active = true }
    override fun hidden() { if (alive) side.active = false }
}

internal fun artworkHeight(maximum: Int, available: Int, padding: Int, title: Int) =
    (available - padding - title).coerceIn(1, maximum)

/** Đo nhãn trước để hai dòng trên Desktop và tên dưới bìa luôn có chỗ. */
private class ProgramTile(a: DesktopActivity, private val desktop: Boolean, private val covers: Boolean) : LinearLayout(a) {
    var gridHeight = 0
    override fun onMeasure(w: Int, h: Int) {
        val space = when {
            desktop -> MeasureSpec.getSize(h)
            covers -> gridHeight
            else -> 0
        }
        if (space > 0) {
            val label = getChildAt(1)
            val width = (MeasureSpec.getSize(w) - paddingLeft - paddingRight).coerceAtLeast(1)
            label.measure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED))
            val art = getChildAt(0).layoutParams
            art.height = artworkHeight(px(if (covers) 144 else 54), space,
                paddingTop + paddingBottom, label.measuredHeight)
            if (desktop) art.width = art.height
        }
        super.onMeasure(w, h)
    }
}

internal class ProgramTiles(
    private val a: DesktopActivity, private val data: List<Program>,
    private val covers: Boolean, private val desktop: Boolean = false
) : BaseAdapter() {
    override fun getCount() = data.size
    override fun getItem(i: Int) = data[i]
    override fun getItemId(i: Int) = i.toLong()
    override fun getView(i: Int, old: View?, parent: ViewGroup): View {
        val game = data[i]
        val col = Ui.colors(a)
        val tile = old as? ProgramTile ?: ProgramTile(a, desktop, covers).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            val gap = px(if (covers) 6 else 4)
            val image = ImageView(a).apply {
                if (covers) {
                    setSurface(rounded(col.fill, Dim.CONTROL_R))
                    clipToOutline = true
                }
                scaleType = if (covers) ImageView.ScaleType.CENTER_CROP else ImageView.ScaleType.FIT_CENTER
            }
            addView(image, if (covers) -1 else px(54), px(if (covers) 144 else 54))
            addView(label(a, Type.SECTION, 600, if (desktop) col.onAccent else col.text).apply {
                gravity = if (covers) Gravity.START else Gravity.CENTER
                maxLines = if (desktop) 2 else 1
                ellipsize = TextUtils.TruncateAt.END
                setPadding(0, gap, 0, 0)
                if (desktop) setShadowLayer(px(3).toFloat(), 0f, 1f, col.scrim)
            }, -1, -2)
        }
        if (covers) tile.gridHeight = parent.measuredHeight - parent.paddingTop - parent.paddingBottom
        val title = game.displayTitle
        tile.interactive(title)
        tile.background = if (game.exe.path == a.shelf.place.selected) tile.rounded(col.select) else null
        val pad = tile.px(if (covers) 6 else 4)
        tile.setPadding(pad, pad, pad, pad)
        a.shelf.icon(game, tile.getChildAt(0) as ImageView, covers)
        (tile.getChildAt(1) as TextView).text = title
        tile.setOnTouchListener(ProgramDrag(game))
        tile.setOnClickListener { a.run(game, origin = tile.getChildAt(0).iconBounds(a.apps.root)) }
        tile.setOnLongClickListener { a.apps.popup(it, a.apps.programMenu(game)); true }
        return tile
    }
}

internal class LibraryApp(a: DesktopActivity) : DesktopApp(a, "library", AppIcon.Kind.LIBRARY, 674, 264) {
    override val name get() = t("Kho game", "Game library")
    private var filter = "all"
    private var query = ""
    private var current: Program? = null
    private var grid: GridView? = null
    override val list get() = grid
    @Volatile private var sizeRequest = 0
    private lateinit var search: SearchField
    private val add get() = t("Thêm game", "Add game")
    override fun build() {
        side.plain = true
        side.items = listOf(
            Sidebar.Item("all", Icon.GRID, palette.accent, t("Tất cả", "All")),
            Sidebar.Item("recent", Icon.CLOCK, palette.accent, t("Gần đây", "Recent")),
            Sidebar.Item("fav", Icon.STAR, palette.accent, t("Yêu thích", "Favorites")),
            Sidebar.Item("local", Icon.DISK, palette.accent, t("Trên máy", "On device")),
            Sidebar.Item("usb", Icon.USB, palette.accent, t("Ổ rời", "External"))
        )
        side.selected = filter
        side.onSelect = { filter = it; current = null; refresh() }
        search = SearchField(a, t("Tìm game", "Find game"))
        search.input.setText(query)
        search.onQuery = { query = it; current = null; refresh() }
        tools.actions.addView(search, dp(154), dp(Dim.HIT))
        tools.addRight(action(Icon.PLUS, add) { shelf.library.add() })
        refresh()
    }
    override fun menus() = listOf(
        MenuGroup(t("Tệp", "File"), listOf(MenuItem(add, Icon.PLUS) { shelf.library.add() })),
        MenuGroup(t("Xem", "View"), side.items.map { row ->
            MenuItem(row.title, row.icon, row.id == filter) { side.selected = row.id; side.onSelect?.invoke(row.id) }
        })
    )
    fun info(p: Program) { current = p; refresh() }
    override fun back(): Boolean {
        if (current == null) return false
        current = null
        refresh()
        return true
    }
    override fun refresh() {
        if (!alive) return
        val mark = capture()
        body.removeAllViews()
        sizeRequest++
        val game = current
        search.visibility = if (game == null) View.VISIBLE else View.GONE
        tools.back = if (game == null) null else ({ back() })
        tools.title = game?.displayTitle ?: name
        if (game != null) {
            details(game)
            return
        }
        val order = shelf.order
        val external = if (filter in listOf("usb", "local")) Otg.places(a).map { it.second.path + "/" } else emptyList()
        val data = shelf.programs.filter { p ->
            p.matchesTitle(query.trim()) && when (filter) {
                "recent" -> p.exe.path in order.recent
                "fav" -> p.exe.path in order.favorites
                "usb", "local" -> external.any { p.exe.path.startsWith(it) } == (filter == "usb")
                else -> true
            }
        }.let { if (filter == "recent") it.sortedBy { p -> order.recent.indexOf(p.exe.path) } else it }
        val view = object : GridView(a) {
            override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
                super.onSizeChanged(w, h, oldw, oldh)
                if (oldh > 0 && h != oldh) (adapter as? ProgramTiles)?.notifyDataSetChanged()
            }
        }.apply {
            numColumns = GridView.AUTO_FIT
            columnWidth = dp(114)
            stretchMode = GridView.STRETCH_COLUMN_WIDTH
            gravity = Gravity.CENTER_HORIZONTAL
            selector = ColorDrawable()
            setPadding(dp(10), dp(6), dp(10), dp(8))
            adapter = ProgramTiles(a, data, true)
        }
        grid = view
        body.addView(view, -1, -1)
        if (data.isEmpty()) body.addView(ScrollView(a).apply {
            isFillViewport = true
            addView(LinearLayout(a).apply {
                orientation = LinearLayout.VERTICAL
                gravity = Gravity.CENTER
                addView(message(if (shelf.programs.isEmpty()) t("Chọn thư mục hoặc EXE từ điện thoại hay ổ OTG.", "Select a folder or EXE on your phone or OTG drive.")
                    else t("Không có game phù hợp", "No matching games")))
                addView(PushButton(a, add, PushButton.Kind.PRIMARY).apply { setOnClickListener { shelf.library.add() } })
            })
        })
        restore(view, data.map { it.exe.path }, mark)
    }
    private fun details(p: Program) {
        val row = KitLine(a)
        val image = ImageView(a).apply {
            setSurface(rounded(palette.fill, Dim.CONTROL_R))
            clipToOutline = true
            scaleType = ImageView.ScaleType.CENTER_CROP
        }
        shelf.icon(p, image, true)
        row.addView(image, dp(120), dp(150))
        val panel = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16), dp(8), dp(8), dp(8))
        }
        row.addView(panel, Line(0, -2, 1f))
        panel.addView(label(a, Type.TITLE, 600).apply { text = p.displayTitle })
        panel.addView(label(a, Type.NOTE).apply { text = p.exe.path })
        val size = label(a, Type.NOTE)
        panel.addView(size)
        panel.addView(PushButton(a, t("Chơi", "Play"), PushButton.Kind.PRIMARY).apply { setOnClickListener { a.run(p) } })
        panel.addView(PushButton(a, t("Cấu hình game", "Game settings")).apply { setOnClickListener { apps.settings(p) } })
        body.addView(ScrollView(a).apply { addView(row, -1, -2) })
        val request = sizeRequest
        val job = shelf.worker.job
        shelf.worker.execute {
            var bytes = 0L
            for (f in p.folder.walkTopDown().onEnter { !java.nio.file.Files.isSymbolicLink(it.toPath()) }) {
                if (Thread.currentThread().isInterrupted || job !== shelf.worker.job || request != sizeRequest) break
                if (f.isFile) bytes += f.length()
            }
            a.runOnUiThread { if (request == sizeRequest && alive) size.text = android.text.format.Formatter.formatFileSize(a, bytes) }
        }
    }
    override fun release() { sizeRequest++; grid = null; super.release() }
}
