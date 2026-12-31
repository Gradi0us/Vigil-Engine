package com.vigil.engine.ui.shell

import android.view.VelocityTracker
import android.widget.ImageView
import com.vigil.engine.*
import com.vigil.engine.Look.t

internal class DockDrop(
    private val a: DesktopActivity, private val dock: Dock, private val cells: List<DockCell>,
    private val wave: DockWave
) {
    private val flight = IconFlight(a)
    private val shelf get() = a.shelf
    private val order get() = shelf.order
    private var game: Program? = null
    private var source: DockCell? = null
    private var image: ImageView? = null
    private var finger = 0f
    private var inside = false
    private var trash = false
    private var before: String? = null
    private var duplicate: DockCell? = null
    val active get() = image != null
    val inDock get() = inside

    fun start(view: ImageView, origin: DockCell?, program: Program?, x: Float, y: Float) {
        inside = false
        trash = false
        game = program
        source = origin
        image = view
        wave.exit()
        if (dock.hidden) dock.reveal()
        dock.hold()
        flight.begin(view, x, y)
        if (origin == null) duplicate = cells.firstOrNull { it.key == program?.exe?.path }
    }

    fun move(x: Float, y: Float) {
        finger = x
        inside = dock.contains(x, y)
        update()
        val p = game
        flight.move(x, y, !inside && source != null && p != null && p.exe.path in order.pins)
    }

    fun update() {
        if (!active) return
        val bin = cells.lastOrNull()
        // Khi mở khe, thùng rác dịch sang phải. Giữ đích khi khe co để tránh bật tắt liên tục.
        val wasTrash = trash
        trash = inside && game != null && bin != null && overTrash(
            finger, dock.center(bin), bin.translationX, bin.width, wasTrash
        )
        duplicate?.alpha = if (inside && !trash) 0f else 1f
        if (!inside || trash) {
            wave.gap(-1, -1)
            wave.edgeScroll(dock.width / 2f)
            return
        }
        wave.edgeScroll(finger)
        val row = source?.section ?: order.pins
        val key = source?.key ?: game?.exe?.path ?: return
        var from = -1
        for (i in cells.indices) if (cells[i].key == key) from = i
        before = null
        var slot = 0
        for (i in cells.indices) {
            val c = cells[i]
            val boundary = dock.center(c) + when {
                from < 0 -> 0f
                from > i -> c.width * .5f
                else -> -c.width * .5f
            }
            if (c.section === row && c.key in row && i != from && finger < boundary) {
                before = c.key
                slot = i
                break
            }
            if (c.section === order.system || c.section === row && c.key in row) slot = i + 1
        }
        if (from in 0 until slot) slot--
        wave.gap(from, slot)
    }

    fun finish(accept: Boolean, velocity: VelocityTracker) {
        val origin = source
        val p = game
        val key = origin?.key ?: p?.exe?.path ?: return
        val row = origin?.section ?: order.pins
        val action = iconAction(accept, inside, trash, origin != null && p != null && key in row)
        inside = false
        trash = false
        duplicate?.alpha = 1f
        duplicate = null
        var target = image
        image = null
        source = null
        game = null
        wave.gap(-1, -1)
        wave.exit()
        if (action == IconAction.INSERT) {
            insertBefore(row, key, before)
            shelf.saveOrder()
        } else if (action == IconAction.UNPIN && row.remove(key)) {
            shelf.saveOrder()
            target = a.paper.iconFor(key)
        }
        dock.afterTouch()
        if (action == IconAction.INSERT || origin != null && action != IconAction.UNPIN)
            target = cells.firstOrNull { it.key == key }?.image ?: target
        velocity.computeCurrentVelocity(1000)
        flight.land(target, velocity.xVelocity, velocity.yVelocity)
        if (action == IconAction.CONFIRM && p != null) confirmRemoval(p)
    }

    private fun confirmRemoval(p: Program) {
        GlassDialog(a).setTitle(p.name)
            .setMessage(t("Chỉ gỡ khỏi kho. Giữ nguyên tệp game.", "Remove the entry and keep all game files?"))
            .setNegativeButton(t("Hủy", "Cancel"), null)
            .setPositiveButton(t("Gỡ", "Remove")) { _, _ ->
                val worker = shelf.worker
                val job = worker.job
                worker.execute {
                    val result = runCatching { job.check(); Library.change(a, p, null) }
                    a.runOnUiThread {
                        if (!worker.active || job !== worker.job) return@runOnUiThread
                        result.fold({ shelf.trim(); shelf.reload() }, { a.toast(it.userText()) })
                    }
                }
            }.show()
    }

    fun stop() {
        duplicate?.alpha = 1f
        duplicate = null
        flight.clear()
        image = null
        source = null
        game = null
    }
}
