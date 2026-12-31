package com.vigil.engine.ui.shell

import android.app.Activity
import android.content.Context
import android.content.ContextWrapper
import android.graphics.RectF
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.widget.FrameLayout
import com.vigil.engine.Store
import com.vigil.engine.ui.glass.Backdrop
import com.vigil.engine.ui.kit.Sheet
import com.vigil.engine.ui.motion.Genie
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui

private tailrec fun Context.owner(): Activity = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext.owner()
    else -> error("WindowHost.activity")
}

internal fun Box.rect() = RectF(x, y, right, bottom)
private fun RectF.box() = Box(left, top, width(), height())

class WindowManager internal constructor(
    private val root: FrameLayout, private val backdrop: Backdrop,
    // Lớp nằm trên Dock cho cửa sổ đang bay.
    private val sky: FrameLayout = root,
    private val dock: WindowAnchors
) {
    private val c = root.context
    private val density = c.resources.displayMetrics.density
    private val prefs = Store.prefs(c)
    private val saved = Placements.decode(try { prefs.getString(Ui.WINDOWS, null).orEmpty() }
        catch (_: ClassCastException) { "" })
    private val order = WindowOrder()
    private val entries = mutableMapOf<String, Entry>()
    private var overview: Overview? = null
    private val hint = SnapPreview(c)
    private var safe = SafeArea.calculate(density)
    private var dockHeight = Ui.px(c, Dim.DOCK_ICON * Ui.dockSize(c)) + 2 * Ui.px(c, 6)
    private var dirty = true
    internal fun insets(value: SafeArea, height: Int) {
        if (value == safe && dockHeight == height) return
        safe = value
        dockHeight = height
        dirty = true
        windows.requestLayout()
        overview?.requestLayout()
    }

    internal var onPlacement: () -> Unit = {}
    internal fun visibleWindows() = entries.values.filter { order[it.app.id] == State.VISIBLE }
        .map { it.frame.committed }

    private val windows: FrameLayout = object : FrameLayout(c) {
        override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
            val w = MeasureSpec.getSize(widthMeasureSpec)
            val h = MeasureSpec.getSize(heightMeasureSpec)
            if (w > 0 && h > 0 && (dirty || w != measuredWidth || h != measuredHeight)) resize(w, h)
            super.onMeasure(widthMeasureSpec, heightMeasureSpec)
        }
        private fun resize(w: Int, h: Int) {
            dirty = false
            val initial = safe.initialBounds(w, h, dockHeight, Ui.px(c, Dim.LIGHT_GAP))
            this@WindowManager.layout = WindowLayout(safe.windowBounds(w, h),
                Ui.dp(c, Dim.SIDEBAR + Dim.HIT * 4), Ui.dp(c, Dim.TITLE * 4), initial)
            for (entry in entries.values.toList()) entry.fit()
            hint.visibility = INVISIBLE
            post { onPlacement() }
        }
        override fun dispatchKeyEvent(event: KeyEvent): Boolean {
            if (order.guest) return false
            return key(event) || super.dispatchKeyEvent(event)
        }
        override fun onDetachedFromWindow() {
            super.onDetachedFromWindow()
            for (entry in entries.values.toList()) entry.release()
        }
    }
    private lateinit var layout: WindowLayout
    var onChange: () -> Unit = {}
    val front: VigilApp? get() = entries[order.front]?.app
    val list: List<VigilApp> get() = order.ids.mapNotNull { entries[it]?.app }
    fun minimized(id: String) = order[id] == State.MINIMIZED
    fun behind(id: String) = order[id] == State.BEHIND
    internal fun thumbnail(id: String) = entries[id]?.thumbnail
    internal fun restyle() = entries.values.forEach { it.frame.restyle() }
    internal fun startMaximized(id: String) { entries[id]?.frame?.zoom(false) }
    fun title(id: String) = entries[id]?.caption

    init {
        windows.clipChildren = false
        windows.clipToPadding = false
        root.addView(windows, -1, -1)
        windows.addView(hint, -1, -1)
    }

    private fun preview(snap: Snap) {
        if (snap == Snap.NONE) hint.visibility = View.INVISIBLE
        else {
            layout.target(snap, hint.box)
            hint.invalidate()
            hint.visibility = View.VISIBLE
        }
    }

    private fun changed() {
        val top = entries[order.front]
        for (e in entries.values) {
            e.frame.active = e === top
            e.isFocusableInTouchMode = e === top
            e.isFocusable = e === top
            e.descendantFocusability = if (e === top) FrameLayout.FOCUS_BEFORE_DESCENDANTS else FrameLayout.FOCUS_BLOCK_DESCENDANTS
            if (e !== top && e.hasFocus()) e.clearFocus()
        }
        if (top != null && !top.hasFocus() && overview == null) top.requestFocus()
        onChange()
    }

    fun open(app: VigilApp, from: RectF? = null) {
        if (app.id in entries) return restore(app.id)
        val entry = Entry(app, from?.box(), entries[order.front]?.frame?.resting?.copy())
        entries[app.id] = entry
        order.show(app.id)
        windows.addView(entry, -1, -1)
        if (::layout.isInitialized) entry.fit()
        entry.frame.install(app.view(entry))
        app.shown()
        entry.requestFocus()
        changed()
    }

    fun close(id: String) {
        val e = entries[id] ?: return
        if (order[id] == State.CLOSING) return
        order.hide(id, State.CLOSING)
        changed()
        e.dismiss()
    }

    fun minimize(id: String) {
        val e = entries[id] ?: return
        if (order[id] != State.VISIBLE) return
        e.thumbnail = e.frame.snapshot(480) ?: e.thumbnail
        order.hide(id, State.MINIMIZED)
        e.app.hidden()
        dock.mask(id, true)
        changed()
        dock.minimize(id) { target ->
            if (minimized(id)) e.shrink(true, target ?: e.anchor())
        }
    }

    fun restore(id: String) {
        val e = entries[id] ?: return
        val previous = order[id]
        if (order.front == id) return
        order.show(id)
        e.bringToFront()
        e.visibility = View.VISIBLE
        if (previous != State.VISIBLE) {
            e.app.shown()
            e.reveal(previous)
        }
        changed()
    }

    fun guestFront(rect: RectF?) {
        var update = !order.guest
        order.guest = true
        for (e in entries.values.toList()) {
            if (order[e.app.id] != State.VISIBLE) continue
            if (rect != null && !RectF.intersects(rect, e.frame.pose.rect())) continue
            order.hide(e.app.id, State.BEHIND)
            update = true
            e.app.hidden()
            e.fade(true)
        }
        if (update) changed()
    }

    fun back(): Boolean {
        overview?.let { it.dismiss(); return true }
        val e = entries[order.front] ?: return false
        e.frame.sheet?.let { it.dismiss(); return true }
        return e.app.back()
    }

    fun key(event: KeyEvent): Boolean {
        overview?.let { return it.handle(event) }
        val e = entries[order.front] ?: return false
        if (event.action != KeyEvent.ACTION_DOWN || event.repeatCount != 0) return false
        if (event.keyCode == KeyEvent.KEYCODE_ESCAPE) {
            e.frame.sheet?.let { it.dismiss(); return true }
            return false
        }
        if (!event.isCtrlPressed) return false
        when (event.keyCode) {
            KeyEvent.KEYCODE_W -> close(e.app.id)
            KeyEvent.KEYCODE_M -> minimize(e.app.id)
            KeyEvent.KEYCODE_TAB -> order.cycle()?.let { restore(it) }
            else -> return false
        }
        return true
    }

    fun overview(guests: List<GuestCard>) {
        overview?.let { it.dismiss(); return }
        val cards = mutableListOf<GuestCard>()
        for (id in order.ids) {
            val e = entries[id] ?: continue
            val bounds = if (minimized(id)) e.anchor() else e.frame.pose.rect()
            cards.add(GuestCard(e.caption, bounds, e.frame.snapshot(900),
                { restore(id) }, { close(id) }, minimized(id)))
        }
        cards.addAll(guests)
        if (cards.isEmpty()) return
        val panel = Overview(c, cards, { layout.initialArea }) {
            windows.alpha = 1f
            windows.importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_AUTO
            overview = null
            root.removeView(it)
            entries[order.front]?.requestFocus()
        }
        overview = panel
        windows.alpha = 0f
        windows.importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS
        root.addView(panel, -1, -1)
        panel.requestFocus()
    }

    private inner class Entry(val app: VigilApp, private val launch: Box?, previous: Box?) : FrameLayout(c), WindowHost {
        override val activity = c.owner()
        var caption = app.name
        var thumbnail: android.graphics.Bitmap? = null
        private val placement = WindowPlacement(app.width * density, app.height * density, previous,
            Ui.dp(c, 24), saved[app.id]?.scaled(density), app.id == "library")
        val frame = WindowFrame(c, backdrop, this, { restore(app.id) }, ::preview, placement, ::persist) {
            onPlacement()
        }
        private val genie = Genie(sky)
        private val scale = Motion(this, Springs.MINIMIZE) { applyScale(it) }.apply { opacityOnly = true }
        private val opacity = Motion(this, Springs.WINDOW_CLOSE) { alpha = 1f - it; genie.fade(1f - it) }.apply { opacityOnly = true }
        private var opening = true
        private var shrinking = false
        private var calm = false
        private val source = Box()
        private val target = Box()
        private var landing: RectF? = null
        private val home = Box()
        private val done: () -> Unit = {
            dock.finish(app.id)
            if (shrinking) visibility = GONE
            frame.visibility = VISIBLE
            frame.alpha = 1f
            if (shrinking) frame.commit(home)
            else if (frame.pose != home && order[app.id] == State.VISIBLE) frame.animateFrom(frame.pose, home)
        }
        init {
            clipChildren = false
            clipToPadding = false
            isFocusableInTouchMode = true
            frame.accessibilityPaneTitle = caption
            addView(frame, 1, 1)
        }
        override fun close() = this@WindowManager.close(app.id)
        override fun minimize() = this@WindowManager.minimize(app.id)
        override fun zoom() = frame.zoom()
        override fun title(s: String) {
            caption = s
            frame.accessibilityPaneTitle = s
            onChange()
        }
        override fun sidebarInset() = Ui.px(c, Dim.TITLE)
        override fun sheet(v: View) {
            val sheet = v as? Sheet ?: Sheet(c, caption, v)
            if (width > 0) sheet.show(frame) else pending = sheet
        }
        private var pending: Sheet? = null

        private fun persist(box: Box) {
            saved[app.id] = box.scaled(1 / density)
            prefs.edit().putString(Ui.WINDOWS, Placements.encode(saved)).apply()
        }

        fun fit() {
            if (opening) {
                frame.limits = layout
                frame.commit(placement.normal(layout))
            } else {
                if (genie.running || scale.running) {
                    genie.clear()
                    scale.stop()
                    done()
                }
                frame.refit(layout)
            }
        }
        override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
            super.onLayout(changed, l, t, r, b)
            if (!opening || !this@WindowManager::layout.isInitialized) return
            opening = false
            pending?.show(frame)
            pending = null
            if (order[app.id] != State.VISIBLE) return
            val start = launch ?: anchor().box()
            if (start.w > 0 && start.h > 0 && !Ui.calm(c)) frame.animateFrom(start)
            opacity.snap(1f)
            fade(false)
        }
        fun anchor(): RectF {
            dock.current(app.id)?.takeUnless { it.isEmpty }?.let { return it }
            val d = Ui.dp(c, Dim.DOCK_ICON)
            return RectF((width - d) / 2, height - d, (width + d) / 2, height.toFloat())
        }
        fun fade(out: Boolean) {
            opacity.to(if (out) 1f else 0f) { if (out) visibility = GONE }
        }
        fun reveal(previous: State?) {
            if (previous == State.MINIMIZED || genie.running || scale.running) {
                val waiting = dock.cancel(app.id)
                dock.mask(app.id, true)
                if (waiting && !genie.running && !scale.running) dock.finish(app.id)
                else shrink(false, anchor())
            } else if (previous == State.CLOSING && !Ui.calm(c)) frame.animateFrom(frame.pose, home)
            fade(false)
        }
        fun dismiss() {
            if (visibility == GONE || opening) return remove()
            if (!genie.running && !scale.running) {
                home.set(frame.resting)
                if (!Ui.calm(c)) frame.contract()
            }
            opacity.to(1f) { remove() }
        }

        private fun remove() {
            release()
            windows.removeView(this)
            onChange()
        }
        fun release() {
            if (entries.remove(app.id) == null) return
            order.remove(app.id)
            dock.finish(app.id)
            genie.clear()
            app.closed()
        }

        private fun applyScale(progress: Float) {
            if (calm) frame.alpha = 1f - progress
            else {
                landing?.let { target.set(it.left, it.top, it.width(), it.height()) }
                frame.transform(source, target, progress)
            }
        }
        fun shrink(out: Boolean, bounds: RectF) {
            shrinking = out
            if (genie.running) return genie.to(out, done, if (out) bounds else null)
            if (out || !scale.running) landing = bounds
            if (scale.running) return scale.to(if (out) 1f else 0f, end = done)
            home.set(frame.resting)
            frame.stop()
            opacity.snap(0f)
            if (opening) {
                dock.finish(app.id)
                visibility = if (out) GONE else VISIBLE
                return
            }
            source.set(frame.pose)
            calm = Ui.calm(c)
            val image = if (!calm) frame.snapshot(1600) else null
            if (image != null) {
                frame.visibility = INVISIBLE
                genie.start(image, source.rect(), bounds, out, !Ui.genie(c), done)
            } else {
                scale.snap(if (out) 0f else 1f)
                scale.to(if (out) 1f else 0f, end = done)
            }
        }
        override fun dispatchTouchEvent(ev: MotionEvent): Boolean {
            if (order[app.id] == State.BEHIND) return false
            if (order[app.id] == State.CLOSING && ev.actionMasked == MotionEvent.ACTION_DOWN &&
                frame.pose.rect().contains(ev.x, ev.y)) {
                restore(app.id)
                return true
            }
            if (ev.actionMasked == MotionEvent.ACTION_DOWN && (genie.running || scale.running) &&
                ev.x >= source.x && ev.x < source.right && ev.y >= source.y && ev.y < source.bottom) {
                if (shrinking) restore(app.id) else minimize()
                return true
            }
            return super.dispatchTouchEvent(ev)
        }
    }
}
