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
    private val mesh = GenieMesh()
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
    private var calm = false
    private val layer = object : View(overlay.context) {
        override fun onDraw(canvas: Canvas) {
            val bitmap = image ?: return
            if (calm) canvas.drawBitmap(bitmap, null, source, paint)
            else canvas.drawBitmapMesh(bitmap, GenieMesh.COLS, GenieMesh.ROWS, mesh.vertices, 0, null, 0, paint)
        }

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
        clear()
        callback?.invoke()
    }

    private fun update(value: Float) {
        if (calm) layer.alpha = 1f - value.coerceIn(0f, 1f)
        else mesh.update(value, source.left, source.top, source.width(), source.height(),
            dock.left, dock.top, dock.width(), dock.height())
        layer.invalidate()
    }

    fun start(bitmap: Bitmap, window: RectF, target: RectF, minimize: Boolean = true,
              end: (() -> Unit)? = null) {
        clear()
        source.set(window)
        dock.set(target)
        image = bitmap
        calm = com.vigil.engine.ui.theme.Ui.calm(overlay.context)
        layer.alpha = 1f
        overlay.addView(layer, ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
        motion.snap(if (minimize) 0f else 1f)
        to(minimize, end)
    }

    fun to(minimize: Boolean, end: (() -> Unit)? = null) {
        if (image == null) return
        minimizing = minimize
        completion = end
        motion.to(if (minimize) 1f else 0f, end = finished)
    }

    fun reverse(end: (() -> Unit)? = null) = to(!minimizing, end)

    fun clear() {
        motion.stop()
        overlay.removeView(layer)
        completion = null
        image = null
    }
}
