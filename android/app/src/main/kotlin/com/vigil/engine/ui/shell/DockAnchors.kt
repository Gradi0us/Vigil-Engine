package com.vigil.engine.ui.shell

import android.graphics.Matrix
import android.graphics.RectF
import android.view.View
import android.view.ViewTreeObserver

/** Cùng hệ tọa độ với các lớp cửa sổ, kể cả khi biểu tượng ở trong một lưới cuộn. */
internal fun View.iconBounds(root: View): RectF? {
    if (!isAttachedToWindow || width <= 0 || height <= 0) return null
    val matrix = Matrix()
    transformMatrixToGlobal(matrix)
    root.transformMatrixToLocal(matrix)
    return RectF(0f, 0f, width.toFloat(), height.toFloat()).also { matrix.mapRect(it) }
}

internal fun interface WindowAnchors {
    fun current(id: String): RectF?
    fun mask(id: String, hide: Boolean) {}
    fun minimize(id: String, start: (RectF?) -> Unit) = start(current(id))
    fun cancel(id: String): Boolean = false
    fun finish(id: String) {}
}

internal class DockAnchors(
    private val dock: Dock, private val scroller: View, private val rail: View,
    private val cells: List<DockCell>, private val leaving: List<DockCell>
) : WindowAnchors, ViewTreeObserver.OnPreDrawListener {
    private val masked = mutableSetOf<String>()
    private val pending = mutableMapOf<String, (RectF?) -> Unit>()
    private val scratch = Box()
    private val targets = mutableMapOf<String, RectF>()

    fun hidden(key: String) = key in masked

    override fun current(id: String): RectF? {
        val key = "min:$id"
        val c = cells.firstOrNull { it.key == key } ?: cells.firstOrNull { it.key == id }
        return c?.takeIf { it.width > 0 }?.let { boundsOf(it, false) }
    }

    override fun mask(id: String, hide: Boolean) {
        val key = "min:$id"
        if (hide) masked.add(key) else masked.remove(key)
        cells.firstOrNull { it.key == key }?.masked = hide
        // Ô đang rời Dock phải tiếp tục ẩn đến khi gỡ.
        if (hide) leaving.firstOrNull { it.key == key }?.masked = true
    }

    override fun minimize(id: String, start: (RectF?) -> Unit) {
        mask(id, true)
        if (pending.isEmpty()) dock.viewTreeObserver.addOnPreDrawListener(this)
        pending["min:$id"] = start
        dock.invalidate()
    }

    override fun onPreDraw(): Boolean {
        if (dock.pendingLayout || dock.changedDuringTouch) return true
        dock.viewTreeObserver.removeOnPreDrawListener(this)
        val callbacks = pending.toMap()
        pending.clear()
        for ((key, start) in callbacks) {
            val c = cells.firstOrNull { it.key == key && it.width > 0 }
            val target = c?.let { boundsOf(it, true) }
            if (target != null) targets[key] = target
            start(target)
        }
        return true
    }

    override fun cancel(id: String): Boolean {
        val key = "min:$id"
        targets.remove(key)
        val waiting = pending.remove(key) != null
        if (waiting && pending.isEmpty()) dock.viewTreeObserver.removeOnPreDrawListener(this)
        return waiting
    }

    override fun finish(id: String) {
        cancel(id)
        mask(id, false)
    }

    // Cập nhật chính RectF mà Genie đang giữ nếu người dùng cuộn hoặc rê chuột khi bay.
    fun track(c: DockCell, hover: Boolean) {
        if (targets.isEmpty()) return
        val target = targets[c.key] ?: return
        boundsOf(c, !hover, target)
    }

    fun clear() {
        if (pending.isNotEmpty()) dock.viewTreeObserver.removeOnPreDrawListener(this)
        pending.clear()
        targets.clear()
        masked.clear()
    }

    private fun boundsOf(c: DockCell, final: Boolean, out: RectF = RectF()): RectF {
        val art = c.artwork
        val image = c.picture
        val dx = if (final) 0f else c.translationX + art.translationX
        val dy = if (final) (if (dock.hidden) dock.height.toFloat() else 0f) else dock.translationY + art.translationY
        dockBounds(dock.x + scroller.x + rail.x - scroller.scrollX + c.left + art.left + dx,
            dock.top + scroller.y + rail.y - scroller.scrollY + c.top + art.top + dy,
            art.pivotX, art.pivotY, if (final) 1f else art.scaleX, if (final) 1f else art.scaleY,
            if (image === art) 0 else image.left, if (image === art) 0 else image.top,
            image.width, image.height, scratch)
        out.set(scratch.x, scratch.y, scratch.right, scratch.bottom)
        return out
    }
}
