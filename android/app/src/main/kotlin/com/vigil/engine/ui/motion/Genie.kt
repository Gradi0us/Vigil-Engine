package com.vigil.engine.ui.motion

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.view.View
import android.view.ViewGroup

/** Hai khung tính theo overlay. Bên gọi giữ ảnh đến khi hiệu ứng kết thúc. */
class Genie(private val overlay: ViewGroup) {
    private var image: Bitmap? = null
    private val source = RectF()
    private val dock = RectF()
    private val from = RectF()
    private var destination: RectF? = null
    private var turn = 0f
    private val mesh = GenieMesh()
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
    private var calm = false
    private var flat = false
    private val layer = object : View(overlay.context) {
        override fun onDraw(canvas: Canvas) {
            val bitmap = image ?: return
            if (calm) canvas.drawBitmap(bitmap, null, source, paint)
            else canvas.drawBitmapMesh(bitmap, GenieMesh.COLS, GenieMesh.ROWS, mesh.vertices, 0, null, 0, paint)
        }

        override fun hasOverlappingRendering() = false

        override fun onDetachedFromWindow() {
            motion.stop()
            image = null
            completion = null
            super.onDetachedFromWindow()
        }
    }
    private var completion: (() -> Unit)? = null
    private val motion: Motion = Motion(layer, Springs.MINIMIZE) { update(it) }.apply { opacityOnly = true }
    val progress get() = motion.value
    val running get() = motion.running
    private var minimizing = true
    private val finished: () -> Unit = {
        val callback = completion
        if (minimizing && !calm) {
            // Ảnh thu nhỏ đã nằm ngay dưới: tan dần để không thấy lúc đổi.
            motion.stop()
            completion = null
            callback?.invoke()
            layer.animate().alpha(0f).setDuration(140).withEndAction(::clear)
        } else {
            clear()
            callback?.invoke()
        }
    }

    private fun update(value: Float) {
        val end = destination
        if (end != null) {
            val k = ((value - turn) / (1f - turn).coerceAtLeast(.00001f)).coerceIn(0f, 1f)
            dock.set(from.left + (end.left - from.left) * k, from.top + (end.top - from.top) * k,
                from.right + (end.right - from.right) * k, from.bottom + (end.bottom - from.bottom) * k)
        }
        if (calm) layer.alpha = 1f - value.coerceIn(0f, 1f)
        else mesh.update(value, source.left, source.top, source.width(), source.height(),
            dock.left, dock.top, dock.width(), dock.height(), flat)
        layer.invalidate()
        // Đuôi lò xo mắt không thấy được: trao ngay cho ảnh thu nhỏ hoặc cửa sổ thật.
        if (!calm && motion.running && (if (minimizing) 1f - value < (if (flat) .004f else .02f) else value < .003f)) finished()
    }

    fun start(bitmap: Bitmap, window: RectF, target: RectF, minimize: Boolean = true,
              flat: Boolean = false, end: (() -> Unit)? = null) {
        clear()
        source.set(window)
        dock.set(target)
        image = bitmap
        this.flat = flat
        calm = com.vigil.engine.ui.theme.Ui.calm(overlay.context)
        layer.alpha = 1f
        overlay.addView(layer, ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
        // Có thể bắt đầu trong pre-draw, sau lượt layout của lớp cha.
        layer.layout(0, 0, overlay.width, overlay.height)
        motion.snap(if (minimize) 0f else 1f)
        to(minimize, end, if (minimize) target else null)
    }

    fun to(minimize: Boolean, end: (() -> Unit)? = null) = to(minimize, end, null)

    internal fun to(minimize: Boolean, end: (() -> Unit)?, target: RectF?) {
        if (image == null) return
        from.set(dock)
        turn = progress
        destination = target
        minimizing = minimize
        completion = end
        motion.to(if (minimize) 1f else 0f, end = finished)
    }

    fun reverse(end: (() -> Unit)? = null) = to(!minimizing, end)

    fun fade(alpha: Float) {
        if (motion.running) layer.alpha = alpha
    }

    fun clear() {
        motion.stop()
        layer.animate().cancel()
        destination = null
        overlay.removeView(layer)
        completion = null
        image = null
    }
}
