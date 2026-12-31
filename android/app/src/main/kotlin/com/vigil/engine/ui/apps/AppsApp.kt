package com.vigil.engine.ui.apps

import com.vigil.engine.*
import android.content.*
import android.view.Gravity
import android.view.InputDevice
import android.view.KeyEvent
import android.view.View
import android.widget.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.shell.WindowHost
import com.vigil.engine.ui.shell.iconBounds
import com.vigil.engine.ui.theme.*
import android.view.MotionEvent
import android.view.DragEvent
import android.view.ViewConfiguration
import android.view.inputmethod.InputMethodManager
import kotlin.math.abs

internal fun startsAppSearch(source: Int, action: Int, meta: Int, unicode: Int): Boolean =
    action == KeyEvent.ACTION_DOWN && source and InputDevice.SOURCE_KEYBOARD == InputDevice.SOURCE_KEYBOARD &&
        meta and (KeyEvent.META_CTRL_ON or KeyEvent.META_ALT_ON or KeyEvent.META_META_ON) == 0 &&
        unicode > 0 && !Character.isISOControl(unicode) && !Character.isWhitespace(unicode)

// ProgramTiles đã chừa 4 dp phía trên biểu tượng.
internal const val APPS_TOP = Dim.GROUP_GAP - Dim.SPACE

internal class ProgramDrag(private val p: Program) : View.OnTouchListener {
    private var y = 0f
    private var x = 0f
    override fun onTouch(v: View, e: MotionEvent): Boolean {
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> { y = e.rawY; x = e.rawX }
            MotionEvent.ACTION_MOVE -> {
                val dy = e.rawY - y
                if (dy > ViewConfiguration.get(v.context).scaledTouchSlop && dy > abs(e.rawX-x)) {
                    v.cancelLongPress()
                    v.startDragAndDrop(ClipData.newPlainText("Vigil", p.name), View.DragShadowBuilder(v), p, 0)
                    y = Float.MAX_VALUE
                }
            }
        }
        return false
    }
}

internal class AppsApp(a: DesktopActivity) : DesktopApp(a, "start", AppIcon.Kind.APPS, 700, 264) {
    override val name get() = t("Ứng dụng", "Apps")
    private var query = shelf.place.detail.takeIf { shelf.place.page == id }.orEmpty()
    override val detail get() = query
    private var grid: GridView? = null
    override val list get() = grid
    private lateinit var search: SearchField
    private var page = 0
    private var filter = "all"

    // Lệnh Tìm trên thanh menu trỏ đến khung tìm kiếm, chưa mở bàn phím.
    fun find() {
        if (alive && !search.input.hasFocus()) {
            search.isFocusableInTouchMode = true
            search.requestFocus()
        }
    }

    override fun view(host: WindowHost): View = super.view(host).also { frame ->
        // Cửa sổ chủ giữ tiêu điểm khi vừa mở. Chỉ nhận phím còn dư của chính cửa sổ này.
        frame.addOnUnhandledKeyEventListener { _, e ->
            if (!alive || apps.front !== this || (!frame.hasFocus() && a.currentFocus !== host) ||
                search.input.hasFocus() || e.isSystem || e.flags and KeyEvent.FLAG_SOFT_KEYBOARD != 0 ||
                !startsAppSearch(e.source, e.action, e.metaState, e.unicodeChar)) false
            else editSearch(false) && search.input.dispatchKeyEvent(e)
        }
    }

    private fun editSearch(showKeyboard: Boolean): Boolean {
        val input = search.input
        if (!input.hasFocus()) {
            input.isFocusableInTouchMode = true
            if (!input.requestFocus()) {
                input.isFocusable = false
                return false
            }
            input.setSelection(input.length())
        }
        if (showKeyboard) a.getSystemService(InputMethodManager::class.java).showSoftInput(input, 0)
        return true
    }

    override fun build() {
        side.items = listOf(
            Sidebar.Item("all", Icon.GRID, palette.accent, t("Tất cả", "All")),
            Sidebar.Item("pins", Icon.DOCK, palette.accent, t("Đã ghim", "Pinned")),
            Sidebar.Item("files", Icon.FOLDER, palette.accent, t("Quản lý tệp", "File Manager")),
            Sidebar.Item("library", Icon.GAMEPAD, palette.accent, t("Kho game", "Game library")),
            Sidebar.Item("settings", Icon.GEAR, palette.accent, t("Cài đặt", "Settings")))
        side.selected = filter
        side.onSelect = {
            if (it == "all" || it == "pins") { filter = it; page = 0; refresh() }
            else { side.selected = filter; apps.open(it, side.icon(it)?.iconBounds(apps.root)) }
        }
        search = SearchField(a, t("Tìm chương trình", "Search programs"))
        search.input.setText(query)
        search.isFocusable = true
        search.setOnClickListener { editSearch(true) }
        search.input.apply {
            isFocusable = false
            showSoftInputOnFocus = false
            setOnClickListener { editSearch(true) }
            val border = onFocusChangeListener
            setOnFocusChangeListener { v, focused ->
                border?.onFocusChange(v, focused)
                if (!focused) isFocusable = false
            }
        }
        search.onQuery = { query = it; page = 0; refresh() }
        tools.actions.addView(search, dp(180), dp(Dim.HIT))
        refresh()
    }
    override fun refresh() {
        if (!alive) return
        val order = shelf.order
        val sorted = shelf.programs.sortedBy { order.apps.indexOf(it.exe.path).takeIf { n -> n >= 0 } ?: Int.MAX_VALUE }
        val data = sorted.filter { it.matchesTitle(query.trim()) && (filter == "all" || it.exe.path in order.pins) }
        val pages = maxOf(1, (data.size+9)/10)
        page = page.coerceIn(0, pages-1)
        val current = data.drop(10*page).take(10)
        val mark = capture()
        body.removeAllViews()
        tools.subtitle = if (pages > 1) "${page+1} / $pages" else ""
        tools.back = if (page > 0) ({ page--; refresh() }) else null
        tools.forward = if (page+1 < pages) ({ page++; refresh() }) else null
        val view = object : GridView(a) {
            private var down = 0f
            private var start = 0f
            private var swipe = false
            private val motion = Motion(this, Springs.PAGE) { translationX = it }
            override fun onInterceptTouchEvent(e: MotionEvent): Boolean {
                if (e.actionMasked == MotionEvent.ACTION_DOWN) {
                    down = e.rawX; start = e.rawY; swipe = false
                }
                if (e.actionMasked == MotionEvent.ACTION_MOVE && abs(e.rawX-down) > dp(12) &&
                    abs(e.rawX-down) > abs(e.rawY-start)) { swipe = true; return true }
                return super.onInterceptTouchEvent(e)
            }
            override fun onTouchEvent(e: MotionEvent): Boolean {
                if (!swipe) return super.onTouchEvent(e)
                val delta = e.rawX-down
                when (e.actionMasked) {
                    MotionEvent.ACTION_MOVE -> motion.snap(delta)
                    MotionEvent.ACTION_CANCEL, MotionEvent.ACTION_UP -> {
                        val go = if (delta < 0) tools.forward else tools.back
                        if (e.actionMasked == MotionEvent.ACTION_UP && abs(delta) > width/4 && go != null)
                            motion.to(if (delta < 0) -width.toFloat() else width.toFloat(), end = go)
                        else motion.to(0f)
                    }
                }
                return true
            }
            override fun performClick() = super.performClick()
        }
        view.numColumns = GridView.AUTO_FIT
        view.columnWidth = dp(96)
        view.stretchMode = GridView.STRETCH_COLUMN_WIDTH
        view.gravity = Gravity.CENTER_HORIZONTAL
        view.selector = view.rounded(palette.select)
        view.setPadding(dp(Dim.ROW_PAD), dp(APPS_TOP), dp(Dim.ROW_PAD), dp(Dim.ROW_PAD))
        view.verticalSpacing = dp(Dim.ROW_PAD)
        view.adapter = ProgramTiles(a, current, false)
        view.setOnDragListener { _, e ->
            val p = e.localState as? Program
            if (p != null && e.action == DragEvent.ACTION_DROP) {
                val target = current.getOrNull(view.pointToPosition(e.x.toInt(), e.y.toInt()))
                if (target != null) {
                    val keys = sorted.map { it.exe.path }
                    order.apps.clear()
                    order.apps.addAll(keys)
                    order.move(order.apps, p.exe.path, keys.indexOf(target.exe.path))
                    shelf.saveOrder()
                }
            }
            p != null
        }
        grid = view
        body.addView(view, -1, -1)
        if (data.isEmpty()) body.addView(message(t("Không có chương trình phù hợp. Mở Kho game để thêm.", "No matching programs. Open Game library to add one.")), -1, -1)
        restore(view, current.map { it.exe.path }, mark)
    }
    override fun release() { grid = null; super.release() }
}
