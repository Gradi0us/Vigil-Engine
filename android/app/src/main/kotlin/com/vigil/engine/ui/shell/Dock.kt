package com.vigil.engine.ui.shell

import com.vigil.engine.*
import android.graphics.Bitmap
import android.graphics.RectF
import android.view.Gravity
import android.view.View
import android.widget.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.*
import android.view.MotionEvent
import android.view.ViewConfiguration
import android.view.DragEvent
import kotlin.math.abs

internal class Dock(private val a: DesktopActivity, private val apps: AppRegistry) : FrameLayout(a) {
    private val glass = DockGlass(a, apps.behind)
    private val scroller = HorizontalScrollView(a)
    private val rail = LinearLayout(a)
    private val cells = mutableListOf<DockCell>()
    private val guests get() = a.guests
    private val shelf get() = a.shelf
    private val order get() = shelf.order
    private val margin = px(6)
    private val slop = ViewConfiguration.get(a).scaledTouchSlop
    private var cell = px(Dim.DOCK_CELL)
    private var size = px(Dim.DOCK_ICON)
    private var safe = SafeArea.calculate(resources.displayMetrics.density)
    val glassHeight get() = size + 2 * margin
    private var windows = emptyList<DesktopWindow>()
    private val dockArea = Box()
    internal val inset get() = maxOf(safe.left, safe.right, margin)
    private val art = IconArt(a)
    private val wave = DockWave(this, glass, scroller, cells)
    val drop = DockDrop(a, this, cells, wave)
    private val press = IconPress(slop)
    private val velocity = android.view.VelocityTracker.obtain()
    private var scrollStart = 0f
    private var zoom = 0f
    private var down = 0f
    private var startY = 0f
    private var pressedItem: DockCell? = null
    private var changedDuringTouch = false
    private var calm = false
    var hidden = false; private set
    var pinned = false; private set
    private val lift = Motion(this, Springs.DOCK) {
        translationY = it * (glassHeight + safe.dockBottom)
    }
    val grip = object : FrameLayout(a) {
        private var x0 = 0f
        private var y0 = 0f
        private var swiped = false

        override fun onTouchEvent(e: MotionEvent): Boolean {
            when (e.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    x0 = e.rawX
                    y0 = e.rawY
                    swiped = false
                }
                MotionEvent.ACTION_MOVE, MotionEvent.ACTION_UP -> {
                    val dy = y0 - e.rawY
                    if (!swiped && dy > maxOf(slop.toFloat(), abs(e.rawX - x0))) {
                        swiped = true
                        isPressed = false
                        reveal()
                    }
                    if (swiped && e.actionMasked == MotionEvent.ACTION_UP && dy > rootView.height * .45f)
                        apps.open("start")
                }
            }
            return swiped || super.onTouchEvent(e)
        }
    }.apply {
        addView(View(a).apply { background = rounded(Ui.colors(a).onAccent); alpha = .65f },
            LayoutParams(px(48), px(3), Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply { bottomMargin = margin })
        visibility = GONE
        interactive(t("Hiện Dock", "Show Dock"))
        setOnClickListener { reveal() }
        setOnHoverListener { _, e ->
            if (e.actionMasked == MotionEvent.ACTION_HOVER_ENTER) reveal()
            false
        }
    }
    private val settle = Runnable { unpin() }
    init {
        clipChildren = false
        clipToPadding = false
        rail.clipChildren = false
        rail.clipToPadding = false
        rail.gravity = Gravity.CENTER_VERTICAL
        scroller.z = glass.z + 1f
        scroller.clipChildren = false
        scroller.clipToPadding = false
        scroller.isHorizontalScrollBarEnabled = false
        scroller.addView(rail, -2, -2)
        addView(glass, LayoutParams(-2, -2, Gravity.CENTER_HORIZONTAL or Gravity.BOTTOM).apply { bottomMargin = safe.dockBottom })
        addView(scroller, LayoutParams(-2, -2, Gravity.CENTER_HORIZONTAL or Gravity.BOTTOM).apply { bottomMargin = safe.dockBottom })
        setOnDragListener { _, event ->
            val p = event.localState as? Program
            if (p == null) false else {
                when (event.action) {
                    DragEvent.ACTION_DRAG_STARTED -> reveal()
                    DragEvent.ACTION_DRAG_ENTERED -> removeCallbacks(settle)
                    DragEvent.ACTION_DRAG_ENDED -> if (pinned) { removeCallbacks(settle); postDelayed(settle, 3000) }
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
    private fun add(key: String, title: String, kind: AppIcon.Kind?, p: Program? = null, pic: Bitmap? = null,
                    section: MutableList<String>? = null, active: Boolean = false, waiting: Boolean = false,
                    click: () -> Unit, more: () -> List<MenuItem> = { emptyList() }) {
        val c = DockCell(a, size, calm, key, title, p, section, active, waiting, click, more)
        val pixels = kotlin.math.ceil(size * maxOf(1.08f, 1f + zoom)).toInt()
        when {
            pic != null -> c.image.setImageBitmap(pic)
            p != null -> art.bind(c.image, p, pixels)
            kind != null -> c.image.setImageBitmap(AppIcon.own(kind, pixels, Ui.dark(a)))
            else -> c.image.setImageBitmap(Tile.letter(title, pixels))
        }
        c.setOnFocusChangeListener { _, on -> if (!isInTouchMode) {
            if (on) { reveal(); wave.point(center(c), android.os.SystemClock.uptimeMillis()) } else wave.exit()
        } }
        c.caption.z = scroller.z + 1f
        addView(c.caption, LayoutParams(-2, -2, Gravity.LEFT or Gravity.TOP))
        cells.add(c)
        rail.addView(c, cell, size + 2*margin)
    }
    private fun divider() {
        val line = View(a).apply { setBackgroundColor(Ui.colors(a).line) }
        cells.lastOrNull()?.dividerAfter = line
        rail.addView(line,
            LinearLayout.LayoutParams(maxOf(1, px(1)), cell*2/3).apply { leftMargin = margin; rightMargin = margin })
    }
    private var last = emptyList<Any?>()
    fun refresh() {
        if (pressedItem != null || drop.active) { changedDuringTouch = true; return }
        val wm = apps.wm
        val open = wm.list
        val idle = open.filter { wm.minimized(it.id) }
        val wins = guests.wins
        val waiting = guests.launching
        val palette = Ui.colors(a)
        calm = Ui.calm(a)
        zoom = if (calm) 0f else Ui.dockZoom(a)
        size = px(Dim.DOCK_ICON * Ui.dockSize(a))
        apps.dockSizeChanged()
        cell = maxOf(px(Dim.HIT), size + margin)
        glass.radius = Ui.dp(a, Dim.inner(Dim.DOCK_R, 6f) * Ui.dockSize(a)) + margin
        val data = listOf(palette, size, zoom, calm, Look.vi(), open, idle, wins.map { it.copy(l = 0, t = 0, r = 0, b = 0) }, waiting, shelf.programs,
            order.pins.toList(), order.system.toList())
        if (data == last) { checkOverlap(); return }
        release()
        last = data
        val pad = (cell - size) / 2
        rail.setPadding(margin - pad, 0, margin - (cell - size - pad), 0)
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
        checkOverlap()
    }
    override fun onMeasure(w: Int, h: Int) {
        val available = MeasureSpec.getSize(w)
        scroller.measure(MeasureSpec.makeMeasureSpec((available-2*maxOf(safe.left, safe.right, margin)).coerceAtLeast(1), MeasureSpec.AT_MOST),
            MeasureSpec.makeMeasureSpec(size + 2*margin, MeasureSpec.EXACTLY))
        glass.measure(MeasureSpec.makeMeasureSpec(scroller.measuredWidth, MeasureSpec.EXACTLY),
            MeasureSpec.makeMeasureSpec(size + 2*margin, MeasureSpec.EXACTLY))
        for (c in cells) c.caption.measure(MeasureSpec.makeMeasureSpec(available, MeasureSpec.AT_MOST), MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED))
        setMeasuredDimension(available, glassHeight + safe.dockBottom)
    }
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        super.onLayout(changed, l, t, r, b)
        dockArea.set(glass.left.toFloat(), (top + glass.top).toFloat(), glass.width.toFloat(), glass.height.toFloat())
        translationY = lift.value * height
        // Chỉ cắt hai đầu khi dải biểu tượng dài hơn màn hình.
        scroller.clipBounds = if (rail.width > scroller.width)
            android.graphics.Rect(0, -size * 2, scroller.width, scroller.height) else null
        checkOverlap()
        wave.layout(cell, size, zoom, calm)
        measured.clear()
        for (c in cells) if (c.width > 0) measured[c.key] = boundsOf(c)
    }
    private val measured = mutableMapOf<String, RectF>()
    fun center(c: DockCell) = scroller.left + c.left + c.width/2f - scroller.scrollX
    fun anchor(id: String): RectF? {
        val c = cells.firstOrNull { it.key == "min:$id" } ?: cells.firstOrNull { it.key == id }
        return if (c != null && c.width > 0) boundsOf(c) else measured["min:$id"] ?: measured[id]
    }
    private fun boundsOf(c: DockCell): RectF {
        val x = center(c).coerceIn(scroller.left.toFloat(), scroller.right.toFloat())
        val y = top + scroller.top + margin.toFloat()
        return RectF(x-size/2, y, x+size/2, y+size)
    }
    fun updateDrop() = drop.update()
    fun hold() { removeCallbacks(settle) }
    fun afterTouch() {
        if (changedDuringTouch) { changedDuringTouch = false; refresh() }
        if (pinned) { hold(); postDelayed(settle, 3000) }
    }

    override fun dispatchHoverEvent(e: MotionEvent): Boolean {
        if (e.actionMasked == MotionEvent.ACTION_HOVER_EXIT || !contains(e.x, e.y + y)) wave.exit()
        else if (pressedItem == null && !drop.active) wave.point(e.x, e.eventTime, e)
        return super.dispatchHoverEvent(e)
    }

    override fun dispatchTouchEvent(e: MotionEvent): Boolean {
        val x = e.x
        val y = e.y + this.y
        if (e.actionMasked == MotionEvent.ACTION_DOWN) {
            if (!contains(x, y) || drop.active) return false
            var item: DockCell? = null
            for (i in cells.indices) if (abs(x - center(cells[i])) <= cell / 2f) item = cells[i]
            pressedItem = item ?: return false
            hold()
            press.down(x, y, e.eventTime, e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE)
            velocity.clear()
            velocity.addMovement(e)
            scrollStart = x
            down = x
            startY = y
            wave.point(x, e.eventTime)
            return true
        }
        val c = pressedItem ?: return true
        val cancel = e.actionMasked == MotionEvent.ACTION_CANCEL || e.actionMasked == MotionEvent.ACTION_POINTER_DOWN
        velocity.addMovement(e)
        if (!cancel) {
            for (i in 0 until e.historySize) press.track(e.getHistoricalX(i), e.getHistoricalY(i) + this.y, e.getHistoricalEventTime(i))
            press.track(x, y, e.eventTime)
            if (press.dragging && c.section != null && !drop.active) drop.start(c.image, c, c.program, down, startY)
            if (drop.active) drop.move(x, y)
            else if (e.actionMasked == MotionEvent.ACTION_MOVE) {
                if (press.moved && abs(x - down) > abs(y - startY) && rail.width > scroller.width) {
                    wave.scroll(scrollStart - x)
                    scrollStart = x
                }
                if (contains(x, y)) wave.point(x, e.eventTime, e) else wave.exit()
            }
        }
        if (cancel || e.actionMasked == MotionEvent.ACTION_UP) {
            pressedItem = null
            wave.exit()
            if (drop.active) drop.finish(!cancel, velocity)
            else {
                if (!cancel && !press.moved && contains(x, y)) {
                    if (press.menu(e.eventTime)) c.performLongClick()
                    else { unpin(); c.performClick() }
                }
                afterTouch()
            }
            velocity.clear()
        }
        return true
    }

    fun insets(value: SafeArea) {
        safe = value
        for (v in listOf(glass, scroller, grip)) {
            val lp = v.layoutParams as LayoutParams
            // Tay nắm nằm trên vùng vuốt của hệ thống để không bị giành thao tác.
            lp.bottomMargin = value.dockBottom + if (v === grip) Ui.px(context, Dim.GAP) else 0
            v.layoutParams = lp
        }
        requestLayout()
    }
    fun contains(x: Float, y: Float) = !hidden && abs(x - width / 2f) <= glass.width * glass.scaleX / 2 &&
        y >= top + translationY && y < top + translationY + glass.height

    fun windowsChanged(value: List<DesktopWindow>) {
        windows = value
        checkOverlap()
    }

    private fun checkOverlap() {
        val next = hideDock(pinned, dockArea, windows, Ui.dockHide(a))
        val goal = if (next) 1f else 0f
        if (hidden == next && (lift.running || lift.value == goal)) return
        hidden = next
        apps.dockSizeChanged()
        if (next) wave.exit()
        grip.visibility = if (hidden) VISIBLE else GONE
        descendantFocusability = if (hidden) FOCUS_BLOCK_DESCENDANTS else FOCUS_AFTER_DESCENDANTS
        lift.to(goal)
    }
    fun reveal() {
        pinned = true
        removeCallbacks(settle)
        postDelayed(settle, 3000)
        checkOverlap()
        apps.bar.refresh()
    }
    fun unpin() {
        if (!pinned) return
        pinned = false
        removeCallbacks(settle)
        checkOverlap()
        apps.bar.refresh()
    }
    fun pause() {
        drop.stop()
        art.clear()
        velocity.clear()
        removeCallbacks(settle)
        pinned = false
        pressedItem = null
        last = emptyList()
        wave.stop()
        for (c in cells) c.stop()
        lift.stop()
    }
    fun release() {
        pressedItem = null
        wave.stop()
        cells.forEach { it.stop(); removeView(it.caption) }
        cells.clear()
        rail.removeAllViews()
        last = emptyList()
    }
    override fun onDetachedFromWindow() { pause(); super.onDetachedFromWindow() }
}
