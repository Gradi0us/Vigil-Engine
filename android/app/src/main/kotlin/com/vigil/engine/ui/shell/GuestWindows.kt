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

internal data class Win(val h: Int, val pid: Int, val state: Int, val l: Int, val t: Int,
                        val r: Int, val b: Int, val title: String) {
    val active get() = state and 1 != 0 && !small
    val small get() = state and 2 != 0
    val full get() = state and 4 != 0
    val id get() = "w:$h"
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
    private var pending: Pair<Program, Program>? = null
    private var starting = 0
    private val owners = mutableMapOf<Int, Program>()
    private val waiting = mutableMapOf<Int, Runnable>()
    private val flights = mutableMapOf<Int, Genie>()
    private val previews = mutableMapOf<Int, Bitmap>()
    var wins = emptyList<Win>()
        private set
    val front get() = wins.firstOrNull { it.active }
    val idle get() = pending == null && starting == 0 && waiting.isEmpty()
    val launching get() = waiting.keys.mapNotNull(owners::get)
    fun owner(w: Win) = owners[w.pid]
    fun picture(w: Win) = previews[w.h]
    fun cancelPending() { pending = null }
    fun launch(ready: Program, original: Program) {
        if (!a.open) {
            if (pending != null) {
                a.toast(t("Đang mở cửa sổ", "Opening a window"))
                return
            }
            pending = ready to original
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
        val timer = waiting.remove(pid) ?: return
        layer.removeCallbacks(timer)
        Engine.deskDo(pid, FREE, 0, 0, 0, 0)
    }

    fun connected() {
        pending?.let { pending = null; launch(it.first, it.second) }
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
        val turn = watchTurn
        worker.execute {
            val rows = windowRows()
            a.runOnUiThread { if (watching && turn == watchTurn && !dead) show(rows) }
        }
    }

    private fun show(next: List<Win>) {
        val before = wins
        val previous = front
        val movedOnly = next.size == before.size && next.indices.all { i ->
            val old = before[i]
            val w = next[i]
            old.h == w.h && old.pid == w.pid && old.state == w.state && old.title == w.title
        }
        val launched = next.any { !it.small && it.pid in waiting && it.active }
        for (w in next) if (!w.small && w.r > w.l) free(w.pid)
        wins = next
        val active = front
        if (movedOnly && !launched && before.isNotEmpty()) {
            if (active != null && a.apps.front == null && active != previous) a.apps.guestFront(area(active))
            a.apps.dock.checkOverlap()
            a.apps.bar.refresh()
            a.paper.peek()
            return
        }
        if (launched) a.apps.dock.unpin()
        if (active != null && (launched || previous?.h != active.h || previous.pid != active.pid ||
            a.apps.front == null && active != previous)) a.apps.guestFront(area(active))
        for (w in before) {
            if (w.small || next.any { it.h == w.h && !it.small }) continue
            val pic = look(w) ?: previews[w.h] ?: continue
            previews[w.h] = pic
            fly(w, pic, true)
        }
        previews.keys.retainAll(next.map { it.h }.toSet())
        for (w in next) if (w.small && previews[w.h] == null) look(w)?.let { previews[w.h] = it }
        a.paper.setGuests(next.any { !it.small })
        a.apps.changed()
    }
    fun touches(w: Win, dock: Box): Boolean {
        val k = screen.width.toFloat() / wide
        val q = screen.height.toFloat() / high
        return dock.touches(screen.left + w.l*k, screen.top + w.t*q, screen.left + w.r*k, screen.top + w.b*q)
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
    private fun fly(w: Win, pic: Bitmap, down: Boolean) {
        val dock = a.apps.dock
        val target = dock.anchor(w.id) ?: dock.anchor(owner(w)?.exe?.path ?: "overview") ?: return
        val genie = flights.getOrPut(w.h) { Genie(layer) }
        val done: () -> Unit = { flights.remove(w.h); if (!down) command(w, FRONT) }
        if (genie.running) genie.to(down, done)
        else genie.start(pic, area(w), target, down, done)
    }
    fun raise(w: Win) {
        a.apps.guestFront(area(w))
        val pic = if (w.small) previews[w.h] ?: look(w) else null
        if (pic == null || a.apps.dock.anchor(w.id) == null) command(w, FRONT)
        else fly(w, pic, false)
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
        Engine.deskDo(w.h, PLACE, if (left) 0 else wide / 2, 0, if (left) wide / 2 else wide, high)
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
        watching = false
        watchTurn++
    }
    fun trim() = previews.clear()
    fun release() {
        waiting.keys.toList().forEach(::free)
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
