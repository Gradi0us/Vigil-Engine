package com.vigil.engine.ui.apps.settings

import android.content.Context
import com.vigil.engine.ui.glass.Contrast
import android.graphics.Bitmap
import android.graphics.Rect
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.View
import android.view.inputmethod.InputMethodManager
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Toast
import com.vigil.engine.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.*

private data class Page(val section: Section, val child: String? = null, var y: Int = 0)

class SettingsView(context: Context, internal val spec: SettingsSpec, internal val scope: SettingsScope) :
    FrameLayout(context), AutoCloseable {
    internal val data = SettingsData(context, scope.game)
    private val work = UiWork()
    private val main = Handler(Looper.getMainLooper())
    private val history = mutableListOf(Page(Section.GENERAL))
    private var cursor = 0
    private val page get() = history[cursor]
    private var closed = false
    private var ready = false
    private var busy = false
    private var blocker: View? = null
    private var query = ""
    private var generation = 0
    private var thumbnail: Bitmap? = null
    private lateinit var toolbar: Toolbar
    private lateinit var search: SearchField
    private lateinit var navigation: ScrollView
    private lateinit var entries: LinearLayout
    private lateinit var content: FrameLayout
    private var scroll: ScrollView? = null
    private var results = emptyList<Setting>()
    private var deviceCard: DeviceCard? = null
    private val sides = mutableListOf<Sidebar>()
    internal var titleChanged: (() -> Unit)? = null
    internal var install: MoiTruong.Job? = null
    internal val actions = SettingsActions(this)
    internal val editing get() = scope.game != null

    init { build() }

    private fun build() {
        val top = if (::navigation.isInitialized) navigation.scrollY else 0
        val c = context
        val colors = Ui.colors(c)
        removeAllViews()
        sides.clear()
        val body = LinearLayout(c)
        val side = column()
        side.setBackgroundColor(colors.sidebar)
        side.setPadding(0, px(Dim.HIT), 0, 0)
        search = SearchField(c, t("Tìm kiếm", "Search"))
        search.input.contentDescription = t("Tìm cài đặt", "Search settings")
        search.input.setOnEditorActionListener { _, _, _ ->
            results.firstOrNull()?.let { openResult(it) }
            true
        }
        search.onQuery = { query = it.trim(); sidebar() }
        side.addView(search, LinearLayout.LayoutParams(MATCH, WRAP).apply {
            marginStart = px(Dim.GAP)
            marginEnd = marginStart
        })
        entries = column()
        navigation = sidebarScroll(entries)
        side.addView(navigation, LinearLayout.LayoutParams(MATCH, 0, 1f))
        body.addView(side, px(Dim.SIDEBAR), MATCH)
        // Pha trước màu vạch trên nền cửa sổ, tránh lộ lớp kính tối bên dưới.
        val seam = Contrast.over(colors.window, colors.line) or Ui.BLACK
        body.addView(View(c).apply { setBackgroundColor(seam) }, maxOf(1, px(Dim.HAIRLINE)), MATCH)
        val right = column().apply { setBackgroundColor(colors.window) }
        toolbar = Toolbar(c).apply { setPadding(px(Dim.GAP), 0, px(Dim.GAP), 0) }
        right.addView(toolbar, MATCH, px(Dim.TITLE))
        right.addView(divider(c), MATCH, maxOf(1, px(Dim.HAIRLINE)))
        content = FrameLayout(c)
        right.addView(content, LinearLayout.LayoutParams(MATCH, 0, 1f))
        body.addView(right, LinearLayout.LayoutParams(0, MATCH, 1f))
        addView(body, MATCH, MATCH)
        query = ""
        sidebar()
        afterLayout(navigation) { navigation.scrollTo(0, top) }
    }

    internal fun column() = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }

    private fun sidebar() {
        sides.clear()
        deviceCard = null
        entries.removeAllViews()
        val state = data.state()
        val c = context
        results = if (query.isBlank()) emptyList() else spec.search(query, state)
        if (query.isNotBlank()) {
            if (results.isEmpty()) entries.addView(label(c, Type.NOTE).apply {
                text = t("Không có kết quả", "No results")
                gravity = Gravity.CENTER
                minimumHeight = px(Dim.ROW)
            }, MATCH, WRAP)
            for (row in results) entries.addView(Row(c).apply {
                title = row.title.text()
                note = row.section.label.text()
                onClick = { openResult(row) }
            }, MATCH, WRAP)
            navigation.scrollTo(0, 0)
            return
        }
        if (!editing) {
            val card = DeviceCard(c) { visit(Page(Section.PC)) }
            deviceCard = card
            entries.addView(card, LinearLayout.LayoutParams(MATCH, px(Dim.ROW)).apply {
                marginStart = px(Dim.GAP)
                marginEnd = marginStart
            })
            deviceCard?.isSelected = page.section == Section.PC
        }
        val available = spec.visible(state).mapTo(mutableSetOf()) { it.section }
        val sections = Section.entries.filter { it != Section.PC && it in available }
        for ((block, list) in sections.groupBy { it.block }) {
            if (block > 1) entries.addView(divider(c), LinearLayout.LayoutParams(MATCH, maxOf(1, px(Dim.HAIRLINE))).apply {
                marginStart = px(Dim.ROW_PAD)
                marginEnd = marginStart
            })
            val side = Sidebar(c)
            side.plain = false
            side.setSurface(null)
            side.setPadding(px(Dim.GAP), px(Dim.SPACE), px(Dim.GAP), px(Dim.SPACE))
            side.items = list.map { it.item(Ui.dark(c)) }
            side.selected = page.section.name
            side.onSelect = { visit(Page(Section.valueOf(it))) }
            sides.add(side)
            entries.addView(side, MATCH, WRAP)
        }
    }

    private fun openResult(row: Setting) {
        search.clear()
        search.input.clearFocus()
        context.getSystemService(InputMethodManager::class.java).hideSoftInputFromWindow(windowToken, 0)
        visit(Page(row.section, row.parent), row.id)
    }

    private fun remember() { scroll?.let { page.y = it.scrollY } }

    private fun visit(next: Page, target: String? = null) {
        remember()
        if (next.section != page.section || next.child != page.child) {
            history.subList(cursor+1, history.size).clear()
            history.add(next)
            cursor++
        }
        render(if (next.child != null) 1 else 0, target)
    }

    internal fun child(row: Setting) = visit(Page(row.section, row.id))

    private fun move(step: Int) {
        remember()
        val subpage = page.child != null
        cursor += step
        render(if (subpage || page.child != null) step else 0)
    }

    fun back(): Boolean {
        if (busy || install != null) return true
        val sheet = getChildAt(childCount-1) as? Sheet
        when {
            sheet != null -> sheet.dismiss()
            query.isNotBlank() -> search.clear()
            cursor > 0 -> move(-1)
            else -> return false
        }
        return true
    }

    private fun render(direction: Int = 0, target: String? = null) {
        if (!ready || closed) return
        val state = data.state()
        val parent = page.child?.let(spec.byId::get)
        if (parent != null && !state.allows(parent)) history[cursor] = Page(page.section)
        generation++
        toolbar.title = page.child?.let { spec.byId[it]?.title }?.text() ?: page.section.label.text()
        toolbar.subtitle = scope.game?.nameWithoutExtension.orEmpty()
        toolbar.back = if (cursor > 0) ({ move(-1) }) else null
        toolbar.forward = if (cursor < history.lastIndex) ({ move(1) }) else null
        deviceCard?.isSelected = page.section == Section.PC
        for (side in sides) side.selected = page.section.name
        val list = column()
        val pad = px(Dim.GROUP_GAP)
        list.setPadding(pad, pad, pad, pad)
        val panel = SettingsPage(this, list)
        val active = spec.visible(state).filter { it.section == page.section && it.parent == page.child }
        val next = ScrollView(context).apply {
            isVerticalScrollBarEnabled = false
            addView(list, MATCH, WRAP)
        }
        content.removeAllViews()
        content.addView(next, MATCH, MATCH)
        scroll = next
        panel.fill(active)
        if (page.child == "components") actions.packages(list)
        if (panel.tiles.isNotEmpty()) {
            fun show(bitmap: Bitmap?) { thumbnail = bitmap; panel.tiles.forEach { it.image = bitmap } }
            if (thumbnail != null) show(thumbnail) else load({ Wall.make(336, 126) }, ::show)
        }
        val restore = page.y
        afterLayout(next) {
            val hit = panel.views[target]
            if (hit != null) {
                val bounds = Rect()
                hit.getDrawingRect(bounds)
                list.offsetDescendantRectToMyCoords(hit, bounds)
                next.scrollTo(0, (bounds.top - pad).coerceAtLeast(0))
                val prior = hit.foreground
                val glow = hit.rounded(Ui.colors(context).accent)
                hit.foreground = glow
                Motion(hit, Springs.PAGE) { glow.alpha = (it * 95).toInt().coerceIn(0, 95) }.apply {
                    opacityOnly = true
                    snap(1f)
                    to(0f) { hit.foreground = prior }
                }
            } else next.scrollTo(0, restore)
        }
        if (direction != 0) {
            val fade = Ui.calm(context)
            Motion(next, Springs.PAGE) {
                if (fade) next.alpha = 1f - it else next.translationX = content.width * direction * it
            }.apply {
                opacityOnly = fade
                snap(1f)
                to(0f)
            }
        }
    }

    internal fun redraw(rebuild: Boolean = false) {
        remember()
        if (rebuild) build() else if (query.isNotEmpty()) sidebar()
        render()
    }

    internal fun toast(message: String) = Toast.makeText(context, message, Toast.LENGTH_LONG).show()

    internal fun <T> load(read: () -> T, done: (T) -> Unit) {
        val turn = generation
        val job = work.job
        work.execute {
            val value = runCatching(read)
            main.post {
                if (work.active && work.job === job && turn == generation && !closed)
                    value.fold(done) { toast(it.userText()) }
            }
        }
    }

    internal fun change(action: () -> Unit, rebuild: Boolean = false) {
        if (busy || closed) return
        busy = true
        val job = work.job
        val shield = View(context).apply { isClickable = true }
        blocker = shield
        addView(shield, MATCH, MATCH)
        work.execute {
            val result = runCatching(action)
            val profile = runCatching { data.readProfile() }
            val diagnostic = PerformanceReports.enabled(context)
            main.post {
                if (work.job !== job || !work.active || closed) return@post
                removeView(shield)
                blocker = null
                busy = false
                result.exceptionOrNull()?.let { toast(it.userText()) }
                profile.onSuccess { data.profile = it }.onFailure { toast(it.userText()) }
                data.diagnostics = diagnostic
                ready = data.profile != null
                if (ready) {
                    redraw(rebuild)
                    if (rebuild) {
                        titleChanged?.invoke()
                        scope.languageChanged?.invoke()
                    }
                } else {
                    content.removeAllViews()
                    content.addView(PushButton(context, t("Thử lại", "Retry")).apply {
                        setOnClickListener { refresh() }
                    }, LayoutParams(WRAP, WRAP, Gravity.CENTER))
                }
            }
        }
    }

    internal fun showProgress(job: MoiTruong.Job, update: () -> Unit) {
        main.post { if (!closed && job === install) update() }
    }

    internal fun runInstall(panel: View, job: MoiTruong.Job, action: () -> Unit) {
        addView(ScrollView(context).apply {
            isFillViewport = true
            addView(panel, MATCH, WRAP)
        }, MATCH, MATCH)
        val overlay = getChildAt(childCount - 1)
        blocker = overlay
        work.execute {
            val result = runCatching(action)
            showProgress(job) {
                install = null
                removeView(overlay)
                blocker = null
                toast(when (val error = result.exceptionOrNull()) {
                    null -> t("Đã cài và kiểm tra tệp", "Installed and verified files")
                    is java.util.concurrent.CancellationException -> t("Đã hủy", "Cancelled")
                    else -> error.userText()
                })
                redraw()
            }
        }
    }

    fun refresh() {
        if (isAttachedToWindow && !closed && !busy && install == null && getChildAt(childCount - 1) !is Sheet) change({})
    }
    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        if (closed) return
        work.start()
        refresh()
    }
    private fun stop() {
        install?.cancel = true
        install = null
        work.stop()
        main.removeCallbacksAndMessages(null)
        blocker?.let(::removeView)
        blocker = null
        busy = false
        generation++
    }
    override fun onDetachedFromWindow() {
        stop()
        super.onDetachedFromWindow()
    }
    override fun close() {
        closed = true
        stop()
        removeAllViews()
        titleChanged = null
    }
}

internal fun divider(c: Context) = View(c).apply { setBackgroundColor(Ui.colors(c).line) }

private fun Section.item(dark: Boolean): Sidebar.Item {
    val (icon, color) = when (this) {
        Section.PC, Section.GENERAL -> Icon.GEAR to Accent.GRAPHITE
        Section.LOOK -> Icon.SUN to Accent.PURPLE
        Section.DESK -> Icon.MONITOR to Accent.BLUE
        Section.SPEED -> Icon.GAUGE to Accent.ORANGE
        Section.IMAGE -> Icon.IMAGE to Accent.PINK
        Section.MEMORY -> Icon.MEMORY to Accent.GREEN
        Section.HARDWARE -> Icon.CPU to Accent.GRAPHITE
        Section.WINDOWS -> Icon.WINDOWS to Accent.BLUE
        Section.INPUT -> Icon.GAMEPAD to Accent.PURPLE
        Section.DISKS -> Icon.DISK to Accent.TEAL
        Section.ADVANCED -> Icon.WRENCH to Accent.GRAPHITE
    }
    return Sidebar.Item(name, icon, if (dark) color.dark else color.light, label.text())
}

private fun afterLayout(view: View, action: () -> Unit) {
    view.addOnLayoutChangeListener(object : View.OnLayoutChangeListener {
        override fun onLayoutChange(v: View, l: Int, t: Int, r: Int, b: Int, ol: Int, ot: Int, or: Int, ob: Int) {
            v.removeOnLayoutChangeListener(this)
            action()
        }
    })
}
