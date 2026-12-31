package com.vigil.engine.ui.shell

import com.vigil.engine.*
import android.graphics.Bitmap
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
    private val glass = DockGlass(a, a.paper.behind)
    private val indicator = DockIndicators(glass, a.paper.behind)
    private val scroller = HorizontalScrollView(a)
    private var contentWidth = 0
    // Các ô đang rời Dock vẫn được vẽ, nhưng không còn chiếm chỗ khi đo đích.
    private val rail = object : FrameLayout(a) {
        override fun onMeasure(w: Int, h: Int) {
            super.onMeasure(MeasureSpec.makeMeasureSpec(contentWidth, MeasureSpec.EXACTLY), h)
        }
    }
    private val leaving = mutableListOf<DockCell>()
    private val reuse = mutableMapOf<String, DockCell>()
    private val lines = arrayOf(DockDivider(a), DockDivider(a))
    private var cursor = 0
    var pendingLayout = true; private set
    private val cells = mutableListOf<DockCell>()
    val anchors = DockAnchors(this, scroller, rail, cells, leaving)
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
    private val wave = DockWave(this, glass, scroller, cells, leaving, lines)
    val drop = DockDrop(a, this, cells, wave)
    private val press = IconPress(slop)
    private val velocity = android.view.VelocityTracker.obtain()
    private var scrollStart = 0f
    private var zoom = 0f
    private var down = 0f
    private var startY = 0f
    private var pressedItem: DockCell? = null
    var changedDuringTouch = false; private set
    private var calm = false
    var hidden = false; private set
    var pinned = false; private set
    private val lift = Motion(this, Springs.DOCK) {
        translationY = it * (glassHeight + safe.dockBottom)
    }
    val grip = DockGrip(a, ::reveal) { apps.open("start") }
    private val settle = Runnable { unpin() }
    init {
        indicator.changed = ::updateIndicators
        clipChildren = false
        clipToPadding = false
        rail.clipChildren = false
        rail.clipToPadding = false
        for (line in lines) rail.addView(line, 1, 1)
        scroller.setOnScrollChangeListener { _, _, _, _, _ -> wave.scrolled() }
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
                    section: MutableList<String>? = null, active: Boolean = false, waiting: Boolean = false, full: Boolean = false,
                    click: () -> Unit, more: () -> List<MenuItem> = { emptyList() }) {
        val old = reuse.remove(key)
        val style = listOf(size, calm, zoom, Ui.colors(a), kind, full)
        val c = if (old != null && old.title == title && old.program == p && old.pic === pic &&
            old.style == style && old.section === section) old else {
            if (old != null) discard(old)
            DockCell(a, size, calm, key, title, p, section, pic, style, old?.motion ?: DockMotion()).also {
                install(it, kind, p, title, full)
            }
        }
        c.alpha = 1f
        c.masked = anchors.hidden(key)
        c.bind(active, waiting, click, more)
        cells.add(c)
        val width = cell + c.slot - size
        c.layoutParams = LayoutParams(width, glassHeight, Gravity.LEFT).apply { leftMargin = cursor }
        cursor += width
    }

    private fun install(c: DockCell, kind: AppIcon.Kind?, p: Program?, title: String, full: Boolean) {
        val pixels = kotlin.math.ceil(c.iconSize * maxOf(1.08f, 1f + zoom)).toInt()
        when {
            p != null -> art.bind(c.image, p, pixels)
            kind != null -> {
                // AppIcon.own đã dựng sẵn ở 155% kích thước truyền vào.
                val side = kotlin.math.ceil(pixels / 1.55f).toInt()
                c.image.setImageBitmap(AppIcon.own(kind, side, Ui.dark(a), full))
            }
            else -> c.image.setImageBitmap(AppIcon.letter(title, pixels, Ui.dark(a), Ui.face(a, 600)))
        }
        c.setOnFocusChangeListener { _, on -> if (!isInTouchMode) {
            if (on) { reveal(); wave.point(center(c), android.os.SystemClock.uptimeMillis()) } else wave.exit()
        } }
        c.caption.z = scroller.z + 1f
        addView(c.caption, LayoutParams(-2, -2, Gravity.LEFT or Gravity.TOP))
        rail.addView(c)
    }

    private fun divider(line: DockDivider) {
        val hair = maxOf(1, px(Dim.HAIRLINE))
        line.after = cells.lastIndex
        line.setBackgroundColor(Ui.colors(a).line)
        line.layoutParams = LayoutParams(hair, cell*2/3, Gravity.LEFT or Gravity.CENTER_VERTICAL).apply {
            leftMargin = cursor + margin
        }
        cursor += hair + 2 * margin
    }

    fun discard(c: DockCell) {
        c.stop()
        removeView(c.caption)
        rail.removeView(c)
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
        val trashFull = apps.trashFull()
        val data = listOf(palette, trashFull, size, zoom, calm, Look.vi(), open, idle,
            idle.map { wm.thumbnail(it.id) }, wins.map { guests.picture(it) },
            wins.map { it.copy(l = 0, t = 0, r = 0, b = 0) }, waiting, shelf.programs,
            order.pins.toList(), order.system.toList(), guests.restoring.toSet())
        if (data == last) { checkOverlap(); return }
        pendingLayout = true
        for (c in cells) reuse[c.key] = c
        for (c in leaving) reuse[c.key] = c
        cells.clear()
        leaving.clear()
        last = data
        val pad = (cell - size) / 2
        cursor = margin - pad
        lines[0].after = -1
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
        if (programs.isNotEmpty() || wins.isNotEmpty()) divider(lines[0])
        for (p in programs) {
            val key = p.exe.path
            val group = wins.filter { guests.owner(it)?.exe == p.exe }
            add(key, p.name, null, p, section = order.pins, active = group.isNotEmpty(),
                waiting = waiting.any { it.exe == p.exe },
                click = { if (group.isEmpty()) a.run(p, origin = anchor(key)) else guests.flip(group.first()) },
                more = { group.flatMap { guests.menu(it) } + apps.programMenu(p) })
        }
        for (w in wins.filter { !it.small && guests.owner(it) == null }) {
            add(w.id, w.title, null, active = true, click = { guests.flip(w) }, more = { guests.menu(w) })
        }
        divider(lines[1])
        for (app in idle) {
            add("min:" + app.id, app.name, app.icon, pic = wm.thumbnail(app.id),
                click = { wm.restore(app.id) }, more = { listOf(MenuItem(t("Đóng", "Close")) { wm.close(app.id) }) })
        }
        for (w in wins.filter { it.small && it.h !in guests.restoring }) {
            add("min:" + w.id, w.title, null, guests.owner(w), pic = guests.picture(w), click = { guests.raise(w) }, more = { guests.menu(w) })
        }
        add("trash", t("Thùng rác", "Trash"), AppIcon.Kind.TRASH, full = trashFull, click = apps::trash, more = apps::trashMenu)
        contentWidth = cursor + margin - (cell - size - pad)
        for (c in reuse.values) {
            c.isEnabled = false
            c.importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS
            c.caption.alpha = 0f
            if (calm || c.width == 0) discard(c) else leaving.add(c)
        }
        reuse.clear()
        rail.requestLayout()
        checkOverlap()
    }
    override fun onMeasure(w: Int, h: Int) {
        val available = MeasureSpec.getSize(w)
        scroller.measure(MeasureSpec.makeMeasureSpec((available-2*maxOf(safe.left, safe.right, margin)).coerceAtLeast(1), MeasureSpec.AT_MOST),
            MeasureSpec.makeMeasureSpec(size + 2*margin, MeasureSpec.EXACTLY))
        glass.measure(MeasureSpec.makeMeasureSpec(available, MeasureSpec.EXACTLY),
            MeasureSpec.makeMeasureSpec(size + 2*margin, MeasureSpec.EXACTLY))
        for (c in cells) c.caption.measure(MeasureSpec.makeMeasureSpec(available, MeasureSpec.AT_MOST), MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED))
        setMeasuredDimension(available, glassHeight + safe.dockBottom)
    }
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        super.onLayout(changed, l, t, r, b)
        dockArea.set(scroller.left.toFloat(), (top + glass.top).toFloat(), scroller.width.toFloat(), glass.height.toFloat())
        translationY = lift.value * height
        // Chỉ cắt hai đầu khi dải biểu tượng dài hơn màn hình.
        scroller.clipBounds = if (rail.width > scroller.width)
            android.graphics.Rect(0, -size * 2, scroller.width, scroller.height) else null
        checkOverlap()
        pendingLayout = false
        wave.layout(cell, size, zoom, calm)
    }

    fun updateIndicators() {
        for (i in cells.indices) {
            val c = cells[i]
            indicator.apply(c, center(c) + c.translationX - glass.left)
        }
    }
    fun center(c: View) = scroller.left + c.left + c.width/2f - scroller.scrollX
    fun anchor(id: String) = anchors.current(id)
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
            for (i in cells.indices) if (abs(x - center(cells[i]) - cells[i].translationX) <= cells[i].width * maxOf(1f, cells[i].artwork.scaleX) / 2f) item = cells[i]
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
    fun contains(x: Float, y: Float) = !hidden && abs(x - width / 2f) <= glass.halfWidth &&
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
        if (calm) lift.snap(goal) else lift.to(goal)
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
        changedDuringTouch = false
        last = emptyList()
        wave.stop()
        for (c in cells) c.stop()
        for (c in leaving) c.stop()
        lift.stop()
    }
    fun release() {
        pressedItem = null
        wave.stop()
        cells.forEach(::discard)
        leaving.forEach(::discard)
        cells.clear()
        leaving.clear()
        anchors.clear()
        last = emptyList()
    }
    override fun onDetachedFromWindow() { anchors.clear(); pause(); super.onDetachedFromWindow() }
}
