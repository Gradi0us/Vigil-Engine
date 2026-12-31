package com.vigil.engine.ui.shell

import com.vigil.engine.*
import com.vigil.engine.ui.kit.*
import android.graphics.Bitmap
import android.graphics.RectF
import android.view.View
import android.widget.*
import com.vigil.engine.Look.t
import android.view.MotionEvent
import com.vigil.engine.ui.motion.Genie
import kotlin.concurrent.thread
import kotlin.math.ceil
import kotlin.math.floor
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui

internal data class Win(val h: Int, val pid: Int, val state: Int, val l: Int, val t: Int,
                        val r: Int, val b: Int, val title: String) {
    val active get() = state and 1 != 0 && !small
    val small get() = state and 2 != 0
    val full get() = state and 4 != 0
    val id get() = "w:$h"

    fun initialBounds(area: Box, wide: Int, high: Int): Box? {
        if (small || full || l <= 0 && t <= 0 && r >= wide && b >= high) return null
        if (r <= l || b <= t || area.w <= 0 || area.h <= 0) return null
        val original = Box(l.toFloat(), t.toFloat(), (r - l).toFloat(), (b - t).toFloat())
        if (state and 8 == 0 && (original.w > area.w || original.h > area.h)) return null
        return WindowLayout(area, 0f, 0f).fit(original.copy()).takeUnless { it == original }
    }
    companion object {
        fun parse(line: String): Win? {
            val f = line.split('\t', limit = 8)
            if (f.size < 8) return null
            val n = IntArray(7) { f[it].toLongOrNull()?.toInt() ?: return null }
            return Win(n[0], n[1], n[2], n[3], n[4], n[5], n[6], f[7])
        }
    }
}

internal class GuestWindows(private val a: DesktopActivity, box: FrameLayout) {
    private val layer = FrameLayout(a).also { box.addView(it, -1, -1) }
    private val screen get() = a.screen
    private val wide get() = a.wide
    private val high get() = a.high
    private val worker get() = a.shelf.worker
    private val monitor = Object()
    @Volatile private var watchTurn = 0
    @Volatile private var watching = false
    @Volatile private var dead = false
    private var pending: Triple<Program, Program, RectF?>? = null
    private val opening = mutableSetOf<Int>()
    private val origins = mutableMapOf<Int, RectF>()
    val restoring = mutableSetOf<Int>()
    private val anchors get() = a.apps.dock.anchors
    private var starting = 0
    private val owners = mutableMapOf<Int, Program>()
    private val waiting = mutableMapOf<Int, Runnable>()
    private val flights = mutableMapOf<Int, Genie>()
    private val previews = mutableMapOf<Int, Bitmap>()
    var wins = emptyList<Win>()
        private set
    var settled = emptyList<DesktopWindow>()
        private set
    private val settle = Runnable { screenChanged() }

    fun screenChanged() {
        layer.removeCallbacks(settle)
        settled = wins.filterNot { it.small }.map {
            val r = area(it)
            DesktopWindow(Box(r.left, r.top, r.width(), r.height()), it.full)
        }
        a.apps.placementChanged()
        a.paper.guestBounds(wins.filterNot { it.small }.map(::area))
    }

    fun insets(safe: SafeArea) {
        // Windows phóng to dùng hết SurfaceView. Giữ tỉ lệ và ánh xạ chạm của ScreenView.
        val lp = screen.layoutParams as FrameLayout.LayoutParams
        val full = wins.any { it.full && !it.small }
        val side = if (full) maxOf(safe.windowLeft, safe.windowRight) else 0
        val bottom = if (full) safe.windowBottom else 0
        if (lp.leftMargin == side && lp.bottomMargin == bottom) return
        lp.setMargins(side, bottom, side, bottom)
        screen.layoutParams = lp
    }

    val front get() = wins.firstOrNull { it.active }
    val idle get() = pending == null && starting == 0 && waiting.isEmpty()
    val launching get() = waiting.keys.mapNotNull(owners::get)
    fun owner(w: Win) = owners[w.pid]
    fun picture(w: Win) = previews[w.h]
    fun cancelPending() { pending = null }
    fun launch(ready: Program, original: Program, origin: RectF?) {
        if (!a.open) {
            if (pending != null) {
                a.toast(t("Đang mở cửa sổ", "Opening a window"))
                return
            }
            pending = Triple(ready, original, origin)
            screen.visibility = View.VISIBLE
            return
        }
        starting++
        val flags = (listOfNotNull(ready.driverMask?.let { "--vg-profile=$it" }) + Store.flags(a)).joinToString(" ")
        val pid = Engine.deskRun(ready.exe.path, ready.args.toTypedArray(), flags)
        starting--
        if (pid <= 0) {
            a.toast("${original.name} · " + EngineText.failure(pid))
            return
        }
        owners[pid] = original
        if (origin != null) origins[pid] = origin
        // Không giữ mặt vẽ vô hạn nếu tiến trình không tạo cửa sổ.
        Engine.deskDo(pid, HOLD, 0, 0, 0, 0)
        val timeout = Runnable { free(pid); a.apps.changed() }
        waiting[pid] = timeout
        layer.postDelayed(timeout, 8000)
        a.shelf.played(original.exe.path)
        a.apps.dock.reveal()
        a.apps.changed()
    }

    private fun free(pid: Int) {
        opening.remove(pid)
        origins.remove(pid)
        val timer = waiting.remove(pid) ?: return
        layer.removeCallbacks(timer)
        Engine.deskDo(pid, FREE, 0, 0, 0, 0)
    }

    fun connected() {
        pending?.let { pending = null; launch(it.first, it.second, it.third) }
        thread(name = "vigil-cua-so", isDaemon = true) {
            var seen = -1
            var turn = -1
            while (true) {
                synchronized(monitor) {
                    while (!dead && !watching) monitor.wait()
                    if (dead) return@thread
                }
                if (turn != watchTurn) {
                    turn = watchTurn
                    seen = -1
                }
                val request = turn
                val changed = Engine.deskWait(seen, 60_000)
                if (!watching || request != watchTurn) continue
                if (changed == seen) continue
                seen = changed
                val rows = windowRows()
                a.runOnUiThread { if (!dead && watching && request == watchTurn) show(rows) }
                Thread.sleep(70)                    // gộp những lần đổi dồn dập
            }
        }

    }
    private fun windowRows() = Engine.deskRows()?.toString(Charsets.UTF_8)?.lineSequence()
        ?.mapNotNull(Win::parse)?.toList().orEmpty()

    fun resume() {
        synchronized(monitor) { watching = true; monitor.notifyAll() }
        if (!a.open) return
        screenChanged()
        val turn = watchTurn
        worker.execute {
            val rows = windowRows()
            a.runOnUiThread { if (watching && turn == watchTurn && !dead) show(rows) }
        }
    }

    private fun place(w: Win, target: Box) {
        Engine.deskDo(w.h, PLACE, ceil(target.x).toInt(), ceil(target.y).toInt(),
            floor(target.right).toInt(), floor(target.bottom).toInt())
    }

    private fun available(dock: Boolean): Box {
        val safe = a.apps.safe
        val box = if (dock) safe.initialBounds(layer.width, layer.height, a.apps.dock.glassHeight,
            Ui.px(a, Dim.LIGHT_GAP)) else safe.windowBounds(layer.width, layer.height)
        val k = wide.toFloat() / maxOf(1, screen.width)
        val q = high.toFloat() / maxOf(1, screen.height)
        val left = ceil((box.x - screen.left) * k).coerceAtLeast(0f)
        val top = ceil((box.y - screen.top) * q).coerceAtLeast(0f)
        return Box(left, top, floor((box.right - screen.left) * k).coerceAtMost(wide.toFloat()) - left,
            floor((box.bottom - screen.top) * q).coerceAtMost(high.toFloat()) - top)
    }

    private fun show(next: List<Win>) {
        val before = wins
        val previous = front
        val movedOnly = next.size == before.size && next.indices.all { i ->
            val old = before[i]
            val w = next[i]
            old.h == w.h && old.pid == w.pid && old.state == w.state && old.title == w.title
        }
        val launched = next.any { !it.small && it.pid in waiting && it.pid !in opening && it.active && it.h !in flights }
        for (w in before) {
            val now = next.firstOrNull { it.h == w.h && it.pid == w.pid }
            if (now == null || now.small != w.small) {
                if (now == null || !now.small) {
                    restoring.remove(w.h)
                    anchors.finish(w.id)
                }
                flights.remove(w.h)?.clear()
                if (w.pid in waiting) free(w.pid)
            }
        }
        wins = next
        insets(a.apps.safe)
        for (w in next) if (!w.small && w.r > w.l && w.pid in waiting && w.pid !in opening && w.h !in flights) {
            val fit = w.initialBounds(available(true), wide, high)
            if (fit != null) place(w, fit)
            val origin = origins.remove(w.pid)
            val pic = if (origin != null && !Ui.calm(a)) look(w) else null
            if (origin == null || pic == null) free(w.pid)
            else {
                val end = if (fit == null) w else w.copy(l = ceil(fit.x).toInt(), t = ceil(fit.y).toInt(),
                    r = floor(fit.right).toInt(), b = floor(fit.bottom).toInt())
                opening.add(w.pid)
                val genie = Genie(a.apps.sky)
                flights[w.h] = genie
                genie.start(pic, area(end), origin, false, !Ui.genie(a)) {
                    flights.remove(w.h)
                    free(w.pid)
                    a.apps.changed()
                }
            }
        }
        val active = front
        if (movedOnly && !launched && before.isNotEmpty()) {
            if (active != null && a.apps.front == null && active != previous) a.apps.guestFront(area(active))
            if (before != next) {
                a.paper.guestBounds(next.filterNot { it.small }.map(::area))
                layer.removeCallbacks(settle)
                layer.postDelayed(settle, 150)
            }
            a.apps.bar.refresh()
            a.paper.peek()
            return
        }
        screenChanged()
        if (launched) a.apps.dock.unpin()
        if (active != null && (launched || previous?.h != active.h || previous.pid != active.pid ||
            a.apps.front == null && active != previous)) a.apps.guestFront(area(active))
        for (w in before) {
            if (w.small || next.none { it.h == w.h && it.pid == w.pid && it.small }) continue
            val pic = look(w) ?: previews[w.h] ?: continue
            previews[w.h] = pic
            minimize(w, pic)
        }
        previews.keys.retainAll(next.map { it.h }.toSet())
        for (w in next) if (w.small && previews[w.h] == null) look(w)?.let { previews[w.h] = it }
        a.paper.setGuests(next.any { !it.small })
        a.apps.changed()
    }
    fun area(w: Win): RectF {
        val k = screen.width.toFloat() / wide
        val q = screen.height.toFloat() / high
        return RectF(screen.left + w.l*k, screen.top + w.t*q, screen.left + w.r*k, screen.top + w.b*q)
    }
    fun look(w: Win): Bitmap? {
        val width = w.r - w.l
        val height = w.b - w.t
        if (width < 8 || height < 8) return null
        val scale = minOf(1f, 560f / maxOf(width, height))
        val pw = maxOf(1, (width * scale).toInt())
        val ph = maxOf(1, (height * scale).toInt())
        val px = IntArray(pw * ph)
        return if (Engine.deskThumb(w.h, px, pw, ph)) Bitmap.createBitmap(px, pw, ph, Bitmap.Config.ARGB_8888) else null
    }
    private fun minimize(w: Win, pic: Bitmap) {
        restoring.remove(w.h)
        anchors.minimize(w.id) { target ->
            if (target == null) anchors.finish(w.id)
            else fly(w, pic, target, true)
        }
    }

    private fun fly(w: Win, pic: Bitmap, target: RectF, down: Boolean) {
        val genie = flights.getOrPut(w.h) { Genie(a.apps.sky) }
        val done: () -> Unit = {
            flights.remove(w.h)
            anchors.finish(w.id)
            if (!down) command(w, FRONT)
        }
        if (genie.running) genie.to(down, done, if (down) target else null)
        else genie.start(pic, area(w), target, down, !Ui.genie(a), done)
    }

    fun raise(w: Win) {
        val pic = if (w.small) previews[w.h] ?: look(w) else null
        val origin = if (pic != null) anchors.current(w.id) else null
        a.apps.guestFront(area(w))
        if (w.h in restoring) {
            if (pic != null && w.h in flights) {
                minimize(w, pic)
                a.apps.changed()
            }
            return
        }
        if (anchors.cancel(w.id) || pic == null || origin == null) {
            anchors.finish(w.id)
            command(w, FRONT)
            return
        }
        restoring.add(w.h)
        anchors.mask(w.id, true)
        fly(w, pic, origin, false)
        a.apps.changed()
    }

    fun flip(w: Win) {
        if (w.active && a.apps.front == null) command(w, SMALL) else raise(w)
    }
    fun close(w: Win) = command(w, CLOSE)
    private fun command(w: Win, op: Int) {
        if (op == SMALL || op == CLOSE) look(w)?.let { previews[w.h] = it }
        Engine.deskDo(w.h, op, 0, 0, 0, 0)
    }
    fun force(w: Win) {
        GlassDialog(a).setTitle(t("Buộc thoát ${w.title}?", "Force quit ${w.title}?"))
            .setMessage(t("Dữ liệu chưa lưu sẽ mất.", "Unsaved changes will be lost."))
            .setPositiveButton(t("Buộc thoát", "Force quit")) { _, _ -> command(w, KILL) }
            .setNegativeButton(t("Hủy", "Cancel"), null).show()
    }
    fun menu(w: Win) = listOf(
        MenuItem(if (w.small) t("Hiện lại", "Restore") else t("Thu nhỏ", "Minimize")) {
            if (w.small) raise(w) else command(w, SMALL)
        },
        MenuItem(t("Nửa trái", "Left half")) { half(w, true) },
        MenuItem(t("Nửa phải", "Right half")) { half(w, false) },
        MenuItem(if (w.full) t("Thu về cỡ cũ", "Restore size") else t("Phóng to", "Maximize")) { command(w, FULL) },
        MenuItem(t("Đóng", "Close")) { close(w) },
        MenuItem(t("Buộc thoát", "Force quit")) { force(w) }
    )
    private fun half(w: Win, left: Boolean) {
        val layout = WindowLayout(available(false), 0f, 0f)
        place(w, layout.target(if (left) Snap.LEFT else Snap.RIGHT, Box()))
        raise(w)
    }
    fun touch(e: MotionEvent): Boolean {
        if (!a.open) return false
        if (e.actionMasked == MotionEvent.ACTION_DOWN) {
            if (a.apps.dock.pinned) a.apps.dock.unpin()
            val x = (e.x - screen.left) * wide / maxOf(1, screen.width)
            val y = (e.y - screen.top) * high / maxOf(1, screen.height)
            wins.firstOrNull { !it.small && x >= it.l && x < it.r && y >= it.t && y < it.b }?.let {
                a.apps.guestFront(area(it))
                if (y < it.t + 48) look(it)?.let { pic -> previews[it.h] = pic }
            }
        }
        e.offsetLocation(-screen.left.toFloat(), -screen.top.toFloat())
        return try { screen.dispatchTouchEvent(e) }
        finally { e.offsetLocation(screen.left.toFloat(), screen.top.toFloat()) }
    }
    fun pause() {
        layer.removeCallbacks(settle)
        watching = false
        watchTurn++
    }
    fun trim() = previews.clear()
    fun release() {
        waiting.keys.toList().forEach(::free)
        wins.forEach { anchors.finish(it.id) }
        restoring.clear()
        flights.values.forEach { it.clear() }
        flights.clear()
        trim()
    }
    fun destroy() {
        synchronized(monitor) { dead = true; monitor.notifyAll() }
        release()
    }
    companion object {
        private const val FRONT = 0
        private const val SMALL = 1
        private const val FULL = 2
        private const val CLOSE = 3
        private const val KILL = 4
        private const val PLACE = 5
        private const val HOLD = 6
        private const val FREE = 7
    }
}
