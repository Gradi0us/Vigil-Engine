package com.vigil.engine.ui.shell

import com.vigil.engine.*
import android.graphics.Bitmap
import android.graphics.RectF
import android.view.Gravity
import android.view.View
import android.widget.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.glass.*
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.*
import android.view.MotionEvent
import android.view.ViewConfiguration
import android.view.DragEvent
import kotlin.math.abs
import kotlin.math.roundToInt

internal fun dockScale(distance: Float, zoom: Float): Float {
    val k = (1f - abs(distance) / 2.5f).coerceIn(0f, 1f)
    return 1f + zoom * k * k * (3f - 2f*k)
}

internal class Dock(private val a: DesktopActivity, private val apps: AppRegistry) : FrameLayout(a) {
    private val glass = GlassPane(a, GlassStyle.DOCK, apps.behind)
    private val scroller = HorizontalScrollView(a)
    private val rail = LinearLayout(a)
    private val label = label(a, Type.SECTION, 600)
    private val cells = mutableListOf<Cell>()
    private val guests get() = a.guests
    private val shelf get() = a.shelf
    private val order get() = shelf.order
    private val margin = px(6)
    private val slop = ViewConfiguration.get(a).scaledTouchSlop
    private var cell = px(Dim.DOCK_CELL)
    private var zoom = 0f
    private var down = 0f
    private var startY = 0f
    private var hover: Cell? = null
    private var dragging: Cell? = null
    private var pressedItem: Cell? = null
    private var changedDuringTouch = false
    private var scrolling = false
    private var menu = false
    private var calm = false
    var hidden = false; private set
    var pinned = false; private set
    private val lift = Motion(this, Springs.DOCK) {
        translationY = it * (cell + 2*margin)
    }
    val grip = FrameLayout(a).apply {
        visibility = GONE
        interactive(t("Hiện Dock", "Show Dock"))
        val bar = View(a)
        bar.background = rounded(Ui.colors(a).onAccent)
        addView(bar, LayoutParams(px(56), px(5), Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply {
            bottomMargin = px(6)
        })
        setOnClickListener { reveal() }
        var y = 0f
        setOnTouchListener { v, event ->
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> { y = event.rawY; lift.stop() }
                MotionEvent.ACTION_MOVE -> lift.snap((1f - (y-event.rawY)/this@Dock.height.coerceAtLeast(1)).coerceIn(0f, 1f))
                MotionEvent.ACTION_UP -> {
                    v.performClick()
                    if (y-event.rawY > apps.root.height*.45f) apps.open("start")
                }
                MotionEvent.ACTION_CANCEL -> hideIfNeeded()
            }
            true
        }
    }
    private val settle = Runnable { unpin() }
    private val press = Runnable {
        val current = pressedItem ?: return@Runnable
        if (dragging == null && current === hover) {
            menu = true
            current.performLongClick()
        }
    }
    init {
        clipChildren = false
        clipToPadding = false
        rail.clipChildren = false
        rail.clipToPadding = false
        rail.gravity = Gravity.CENTER_VERTICAL
        scroller.clipChildren = false
        scroller.clipToPadding = false
        scroller.isHorizontalScrollBarEnabled = false
        scroller.addView(rail, -2, -2)
        addView(glass, LayoutParams(-2, -2, Gravity.CENTER_HORIZONTAL or Gravity.BOTTOM).apply { bottomMargin = margin })
        addView(scroller, LayoutParams(-2, -2, Gravity.CENTER_HORIZONTAL or Gravity.BOTTOM).apply { bottomMargin = margin })
        label.visibility = INVISIBLE
        label.maxWidth = px(200)
        label.maxLines = 1
        label.ellipsize = android.text.TextUtils.TruncateAt.END
        label.setPadding(px(9), px(5), px(9), px(5))
        addView(label, LayoutParams(-2, -2))
        setOnDragListener { _, event ->
            val p = event.localState as? Program
            if (p == null) false else {
                when (event.action) {
                    DragEvent.ACTION_DRAG_STARTED -> reveal()
                    DragEvent.ACTION_DRAG_ENTERED -> removeCallbacks(settle)
                    DragEvent.ACTION_DRAG_ENDED -> if (pinned) postDelayed(settle, 3000)
                    DragEvent.ACTION_DROP -> {
                        val pins = cells.filter { it.program != null && it.key in order.pins }
                        val at = pins.firstOrNull { event.x < center(it) }?.let { order.pins.indexOf(it.key) } ?: -1
                        order.move(order.pins, p.exe.path, if (at < 0) order.pins.size else at)
                        shelf.saveOrder()
                    }
                }
                true
            }
        }
    }
    private inner class Cell(
        val key: String, val title: String, val program: Program?, val section: MutableList<String>?,
        val active: Boolean, val waiting: Boolean, val click: () -> Unit, val more: () -> List<MenuItem>
    ) : FrameLayout(a) {
        val image = ImageView(a)
        private val swell = Motion(image, Springs.DOCK) {
            image.scaleX = it
            image.scaleY = it
        }
        private val bounce = Motion(image, Springs.MOVE) { image.translationY = -it * cell * .32f }
        private val up: () -> Unit = { jump(true) }
        private val rest: () -> Unit = { jump(false) }
        private fun jump(high: Boolean) {
            if (waiting && isAttachedToWindow && !calm) bounce.to(if (high) 1f else 0f, end = if (high) rest else up)
        }
        fun target(k: Float) {
            if (calm) swell.snap(1f) else swell.to(k)
        }
        init {
            interactive(title)
            clipChildren = false
            val size = px(Dim.DOCK_ICON * Ui.dockSize(a))
            image.pivotX = size/2f
            image.pivotY = size.toFloat()
            addView(image, LayoutParams(size, size, Gravity.CENTER))
            swell.snap(1f)
            if (active) addView(View(a).apply { background = rounded(Ui.colors(a).text) },
                LayoutParams(px(4), px(3), Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL))
            setOnClickListener { click() }
            setOnLongClickListener {
                val items = more()
                if (items.isNotEmpty()) apps.popup(it, items)
                items.isNotEmpty()
            }
            setOnFocusChangeListener { _, on -> if (!isInTouchMode) {
                if (on) { reveal(); focusAt(center(this)) } else clearHot()
            } }
        }
        override fun onAttachedToWindow() { super.onAttachedToWindow(); jump(true) }
        fun stop() { bounce.stop(); swell.stop() }
    }
    private fun add(key: String, title: String, kind: AppIcon.Kind?, p: Program? = null, pic: Bitmap? = null,
                    section: MutableList<String>? = null, active: Boolean = false, waiting: Boolean = false,
                    click: () -> Unit, more: () -> List<MenuItem> = { emptyList() }) {
        val c = Cell(key, title, p, section, active, waiting, click, more)
        when {
            pic != null -> c.image.setImageBitmap(pic)
            p != null -> shelf.icon(p, c.image)
            kind != null -> c.image.setImageBitmap(AppIcon.own(kind, cell, Ui.dark(a)))
            else -> c.image.setImageBitmap(Tile.letter(title, cell))
        }
        cells.add(c)
        rail.addView(c, cell, cell)
    }
    private fun divider() {
        rail.addView(View(a).apply { setBackgroundColor(Ui.colors(a).line) },
            LinearLayout.LayoutParams(maxOf(1, px(1)), cell*2/3).apply { leftMargin = margin; rightMargin = margin })
    }
    private var last = emptyList<Any?>()
    fun refresh() {
        if (pressedItem != null) { changedDuringTouch = true; return }
        val wm = apps.wm
        val open = wm.list
        val idle = open.filter { wm.minimized(it.id) }
        val wins = guests.wins
        val waiting = guests.launching
        val palette = Ui.colors(a)
        calm = Ui.calm(a)
        zoom = if (calm) 0f else Ui.dockZoom(a)
        cell = maxOf(px(Dim.HIT), px(Dim.DOCK_CELL*Ui.dockSize(a)))
        val data = listOf(palette, cell, zoom, calm, Look.vi(), open, idle, wins, waiting, shelf.programs,
            order.pins.toList(), order.system.toList())
        if (data == last) { hideIfNeeded(); return }
        release()
        last = data
        label.background = rounded(palette.window, Dim.MENU_R)
        label.setTextColor(palette.text)
        rail.setPadding(margin, 0, margin, 0)
        val own = apps.own.associateBy { it.id }
        val overview = "overview"
        val keys = own.keys + overview
        order.system.retainAll(keys)
        order.system.addAll(keys.filterNot(order.system::contains))
        for (id in order.system) {
            val app = own[id]
            if (app == null) {
                add(id, t("Mọi cửa sổ", "All windows"), AppIcon.Kind.WINDOWS, section = order.system,
                    click = apps::overview, more = { apps.bar.windowItems() })
            } else add(id, app.name, app.icon, section = order.system, active = app in open,
                click = { if (apps.front == app) wm.minimize(id) else apps.open(id) },
                more = {
                    if (app in wm.list) listOf(
                        MenuItem(t("Hiện", "Show")) { wm.restore(id) },
                        MenuItem(t("Đóng", "Close")) { wm.close(id) }
                    ) else listOf(MenuItem(t("Mở", "Open")) { apps.open(id) })
                })
        }
        val games = shelf.programs.associateBy { it.exe.path }
        val programs = (order.pins.mapNotNull(games::get) + waiting + wins.mapNotNull(guests::owner)).distinctBy { it.exe.path }
        if (programs.isNotEmpty() || wins.isNotEmpty()) divider()
        for (p in programs) {
            val key = p.exe.path
            val group = wins.filter { guests.owner(it)?.exe == p.exe }
            add(key, p.name, null, p, section = order.pins, active = group.isNotEmpty(),
                waiting = waiting.any { it.exe == p.exe },
                click = { if (group.isEmpty()) a.run(p) else guests.flip(group.first()) },
                more = { group.flatMap { guests.menu(it) } + apps.programMenu(p) })
        }
        for (w in wins.filter { !it.small && guests.owner(it) == null }) {
            add(w.id, w.title, null, active = true, click = { guests.flip(w) }, more = { guests.menu(w) })
        }
        divider()
        for (app in idle) {
            add("min:" + app.id, app.name, app.icon, pic = apps.snapshot(app),
                click = { wm.restore(app.id) }, more = { listOf(MenuItem(t("Đóng", "Close")) { wm.close(app.id) }) })
        }
        for (w in wins.filter { it.small }) {
            add(w.id, w.title, null, pic = guests.picture(w), click = { guests.raise(w) }, more = { guests.menu(w) })
        }
        add("trash", t("Thùng rác", "Trash"), AppIcon.Kind.TRASH, click = apps::trash, more = apps::trashMenu)
        requestLayout()
        hideIfNeeded()
    }
    override fun onMeasure(w: Int, h: Int) {
        val available = MeasureSpec.getSize(w)
        scroller.measure(MeasureSpec.makeMeasureSpec((available-2*margin).coerceAtLeast(1), MeasureSpec.AT_MOST),
            MeasureSpec.makeMeasureSpec(cell, MeasureSpec.EXACTLY))
        glass.measure(MeasureSpec.makeMeasureSpec(scroller.measuredWidth, MeasureSpec.EXACTLY),
            MeasureSpec.makeMeasureSpec(cell+margin/2, MeasureSpec.EXACTLY))
        label.measure(MeasureSpec.makeMeasureSpec(available, MeasureSpec.AT_MOST), MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED))
        setMeasuredDimension(available, cell + margin*2)
    }
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        super.onLayout(changed, l, t, r, b)
        scroller.translationY = -margin/4f
        label.translationY = -label.height - cell*zoom
        measured.clear()
        for (c in cells) if (c.width > 0) measured[c.key] = boundsOf(c)
    }
    private val measured = mutableMapOf<String, RectF>()
    private fun center(c: Cell) = scroller.left + c.left + c.width/2f - scroller.scrollX
    fun anchor(id: String): RectF? {
        val c = cells.firstOrNull { it.key == "min:$id" } ?: cells.firstOrNull { it.key == id }
        return if (c != null && c.width > 0) boundsOf(c) else measured["min:$id"] ?: measured[id]
    }
    private fun boundsOf(c: Cell): RectF {
        val x = center(c).coerceIn(scroller.left.toFloat(), scroller.right.toFloat())
        val y = top + scroller.top.toFloat()
        return RectF(x-cell/2, y, x+cell/2, y+cell)
    }
    private fun focusAt(x: Float) {
        var next: Cell? = null
        for (i in cells.indices) {
            val c = cells[i]
            val d = (x-center(c))/cell
            if (abs(d) <= .5f) next = c
            c.target(dockScale(d, zoom))
        }
        if (hover === next && !scrolling) return
        hover = next
        label.visibility = if (next == null) INVISIBLE else VISIBLE
        if (next != null) {
            label.text = next.title
            label.measure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.AT_MOST), MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED))
            label.translationX = (center(next)-label.measuredWidth/2f).coerceIn(0f, maxOf(0, width-label.measuredWidth).toFloat())
        }
    }
    private fun clearHot() {
        hover = null
        label.visibility = INVISIBLE
        for (i in cells.indices) cells[i].target(1f)
    }
    override fun dispatchHoverEvent(e: MotionEvent): Boolean {
        if (e.actionMasked == MotionEvent.ACTION_HOVER_EXIT) clearHot() else focusAt(e.x)
        return super.dispatchHoverEvent(e)
    }
    override fun dispatchTouchEvent(e: MotionEvent): Boolean {
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                if (hidden) return false
                if (e.x < scroller.left || e.x >= scroller.right) return false
                down = e.x
                startY = e.y
                scrolling = false
                menu = false
                focusAt(down)
                pressedItem = hover ?: return false
                removeCallbacks(settle)
                postDelayed(press, ViewConfiguration.getLongPressTimeout().toLong())
            }
            MotionEvent.ACTION_MOVE -> {
                val c = pressedItem ?: return true
                if (menu) return true
                if (abs(e.x-down) > slop || abs(e.y-startY) > slop) removeCallbacks(press)
                if (startY-e.y > slop*2 && c.section != null) dragging = c
                if (dragging == null && scroller.canScrollHorizontally(if (e.x < down) 1 else -1) &&
                    abs(e.x-down) > slop && abs(e.x-down) > abs(e.y-startY)) {
                    scroller.scrollBy((down-e.x).roundToInt(), 0)
                    down = e.x
                    scrolling = true
                }
                if (dragging != null) {
                    c.translationX = e.x-center(c)
                    c.translationY = minOf(0f, e.y-startY)
                    c.translationZ = margin.toFloat()
                }
                if (e.x < scroller.left+margin) scroller.scrollBy(-margin, 0)
                if (e.x > scroller.right-margin) scroller.scrollBy(margin, 0)
                focusAt(e.x)
            }
            MotionEvent.ACTION_CANCEL, MotionEvent.ACTION_UP -> {
                removeCallbacks(press)
                val c = dragging
                val target = hover
                val accept = !scrolling && !menu && e.actionMasked == MotionEvent.ACTION_UP && pressedItem != null
                if (c != null) {
                    c.translationX = 0f
                    c.translationY = 0f
                    c.translationZ = 0f
                    val row = c.section
                    if (accept && row != null && (target?.section === row || c.key !in row)) {
                        val at = if (target?.section === row) row.indexOf(target.key) else -1
                        order.move(row, c.key, if (at >= 0) at else row.size)
                        shelf.saveOrder()
                    }
                }
                dragging = null
                pressedItem = null
                clearHot()
                if (accept && c == null) target?.performClick()
                if (changedDuringTouch) { changedDuringTouch = false; refresh() }
                if (pinned) postDelayed(settle, 3000)
            }
        }
        return true
    }
    private fun hideIfNeeded() {
        val overlapping = apps.front == null && guests.wins.any {
            !it.small && guests.area(it).bottom > apps.root.height - cell - margin
        }
        hidden = !pinned && guests.launching.isEmpty() && (Ui.dockHide(a) || overlapping)
        grip.visibility = if (hidden) VISIBLE else GONE
        lift.to(if (hidden) 1f else 0f)
    }
    fun reveal() {
        pinned = true
        removeCallbacks(settle)
        postDelayed(settle, 3000)
        hideIfNeeded()
        apps.bar.refresh()
    }
    fun unpin() {
        pinned = false
        removeCallbacks(settle)
        hideIfNeeded()
        apps.bar.refresh()
    }
    fun pause() {
        removeCallbacks(press)
        removeCallbacks(settle)
        pinned = false
        pressedItem = null
        dragging = null
        last = emptyList()
        for (c in cells) c.stop()
        lift.stop()
    }
    fun release() {
        pressedItem = null
        dragging = null
        hover = null
        label.visibility = INVISIBLE
        cells.forEach { it.stop() }
        cells.clear()
        rail.removeAllViews()
        last = emptyList()
    }
    override fun onDetachedFromWindow() { pause(); super.onDetachedFromWindow() }
}
