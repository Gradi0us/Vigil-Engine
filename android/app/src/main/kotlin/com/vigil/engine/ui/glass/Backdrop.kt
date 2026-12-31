package com.vigil.engine.ui.glass

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.RenderNode
import android.os.SystemClock
import android.view.View
import android.view.ViewTreeObserver
import android.widget.FrameLayout

interface Backdrop {
    val version: Int
    fun draw(canvas: Canvas, pane: View)
    fun attach(pane: View) {}
    fun detach(pane: View) {}
}

/** Hai ma trận toàn cục bao gồm cả điểm neo, cuộn và phép biến đổi của mọi cha. */
private class Placement {
    private val source = Matrix()
    private val destination = Matrix()
    private val inverse = Matrix()
    private val cached = Matrix()

    fun moved(view: View): Boolean {
        source.reset()
        view.transformMatrixToGlobal(source)
        if (cached == source) return false
        cached.set(source)
        return true
    }

    fun begin(canvas: Canvas, pane: View, view: View): Boolean {
        destination.reset()
        pane.transformMatrixToGlobal(destination)
        if (!destination.invert(inverse)) return false
        source.reset()
        view.transformMatrixToGlobal(source)
        canvas.save()
        canvas.concat(inverse)
        canvas.concat(source)
        return true
    }
}

private class Consumers {
    private val views = ArrayList<View>()
    val empty get() = views.isEmpty()
    fun add(pane: View) { if (!views.contains(pane)) views.add(pane) }
    fun remove(pane: View) { views.remove(pane) }
    fun changed() {
        for (i in views.indices) views[i].invalidate()
    }
}

/** Ghi con một lần. Khung xem trước chạy riêng, không đọc lại bộ đệm GPU. */
open class BackdropSource(c: Context) : FrameLayout(c), Backdrop, ViewTreeObserver.OnPreDrawListener, Runnable {
    override var version = 0
        protected set
    private val node = RenderNode("Backdrop")
    private val placement = Placement()
    private val consumers = Consumers()
    private var preview: Preview? = null
    private var nextSample = 0L
    private var pending = false
    private var dirty = true
    private var recording = false
    private var reportedDirty = false
    private var shown = false

    override fun attach(pane: View) {
        var parent = pane.parent
        while (parent != null) {
            require(parent !== this) { "Kính phải nằm ngoài nguồn" }
            parent = parent.parent
        }
        consumers.add(pane)
        if (preview == null) schedule()
    }

    override fun detach(pane: View) {
        consumers.remove(pane)
        if (consumers.empty) releasePreview()
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        viewTreeObserver.addOnPreDrawListener(this)
        dirty = true
    }

    override fun onDetachedFromWindow() {
        viewTreeObserver.removeOnPreDrawListener(this)
        releasePreview()
        node.discardDisplayList()
        version++
        consumers.changed()
        super.onDetachedFromWindow()
    }

    private fun releasePreview() {
        removeCallbacks(this)
        pending = false
        preview = null
        nextSample = 0
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        releasePreview()
        node.setPosition(0, 0, w, h)
        dirty = true
    }

    override fun onDescendantInvalidated(child: View, target: View) {
        dirty = true
        super.onDescendantInvalidated(child, target)
    }

    override fun onPreDraw(): Boolean {
        val moved = placement.moved(this)
        val visible = isShown
        val changed = dirty || (isDirty && !reportedDirty)
        // Lớp khuất có thể giữ cờ bẩn nhiều khung. Chỉ báo một lần đến khi vẽ.
        if (visible != shown || (visible && (changed || moved))) {
            if (visible && (changed || !shown)) schedule()
            shown = visible
            dirty = false
            reportedDirty = true
            version++
            consumers.changed()
        }
        return true
    }

    private fun schedule() {
        if (pending || consumers.empty || !isAttachedToWindow || width == 0 || height == 0) return
        pending = true
        postDelayed(this, (nextSample - SystemClock.uptimeMillis()).coerceAtLeast(0))
    }

    override fun run() {
        pending = false
        if (!isAttachedToWindow || !isShown || consumers.empty || width == 0 || height == 0) return
        val small = preview ?: Preview(width, height).also { preview = it }
        small.reset()
        val canvas = small.canvas
        val save = canvas.save()
        try {
            background?.draw(canvas)
            super.dispatchDraw(canvas)
        } catch (error: RuntimeException) {
            // Một số con chỉ nhận canvas GPU. Giữ ảnh tốt gần nhất khi gặp bitmap phần cứng.
            if (error.message?.contains("hardware bitmap", ignoreCase = true) != true) throw error
            nextSample = SystemClock.uptimeMillis() + 160
            return
        } finally {
            canvas.restoreToCount(save)
        }
        small.finish()
        nextSample = SystemClock.uptimeMillis() + if (GlassTier.current(isHardwareAccelerated) == GlassTier.BITMAP) 48 else 160
        version++
        consumers.changed()
    }

    override fun dispatchDraw(canvas: Canvas) {
        reportedDirty = false
        if (!canvas.isHardwareAccelerated || width == 0 || height == 0) {
            super.dispatchDraw(canvas)
            return
        }
        recording = true
        val output = node.beginRecording()
        try {
            super.dispatchDraw(output)
        } finally {
            node.endRecording()
            recording = false
        }
        canvas.drawRenderNode(node)
    }

    override fun draw(canvas: Canvas, pane: View) {
        if (recording || !isAttachedToWindow || !isShown || !placement.begin(canvas, pane, this)) return
        if (GlassTier.current(canvas.isHardwareAccelerated) != GlassTier.BITMAP && node.hasDisplayList()) {
            background?.draw(canvas)
            canvas.drawRenderNode(node)
        } else preview?.draw(canvas, (pane as? GlassPane)?.glass)
        canvas.restore()
    }
}

/** Ảnh cửa sổ do bên chụp cung cấp, khung đích theo tọa độ của anchor, mặc định là gốc cửa sổ. */
class BitmapBackdrop(private val anchor: View? = null) : Backdrop {
    private val consumers = Consumers()
    private val placement = Placement()
    private val paint = Paint(Paint.FILTER_BITMAP_FLAG)
    private val bounds = RectF()
    private val imageRect = RectF()
    private var bitmap: Bitmap? = null
    private var preview: Preview? = null
    private var revision = 0
    private var oldWidth = 0
    private var oldHeight = 0
    override val version: Int
        get() {
            if (anchor != null && (placement.moved(anchor) || anchor.width != oldWidth || anchor.height != oldHeight)) {
                oldWidth = anchor.width
                oldHeight = anchor.height
                revision++
            }
            return revision
        }

    /** Gọi trên luồng giao diện khi có ảnh mới. Ảnh thuộc về bên gọi. */
    fun update(image: Bitmap?, frame: RectF? = null) {
        if (frame != null) bounds.set(frame) else bounds.setEmpty()
        if (image == null) {
            preview = null
        } else {
            imageRect.set(0f, 0f, image.width.toFloat(), image.height.toFloat())
            val old = bitmap
            val small = if (old?.width == image.width && old.height == image.height) preview else null
            val target = small ?: Preview(image.width, image.height)
            target.reset()
            val readable = if (image.config == Bitmap.Config.HARDWARE)
                image.copy(Bitmap.Config.ARGB_8888, false) else image
            if (readable != null) {
                target.canvas.drawBitmap(readable, null, imageRect, paint)
            }
            target.finish()
            preview = target
        }
        bitmap = image
        revision++
        consumers.changed()
    }

    override fun attach(pane: View) = consumers.add(pane)
    override fun detach(pane: View) = consumers.remove(pane)

    override fun draw(canvas: Canvas, pane: View) {
        val image = bitmap ?: return
        val view = anchor ?: pane.rootView
        if (image.isRecycled || !placement.begin(canvas, pane, view)) return
        val full = bounds.isEmpty
        if (!full) canvas.translate(bounds.left, bounds.top)
        canvas.scale((if (full) view.width.toFloat() else bounds.width()) / image.width,
            (if (full) view.height.toFloat() else bounds.height()) / image.height)
        if (pane is GlassPane && pane.glass === GlassStyle.MENU_BAR && image.config != Bitmap.Config.HARDWARE)
            canvas.drawBitmap(image, null, imageRect, paint)
        else if (GlassTier.current(canvas.isHardwareAccelerated) == GlassTier.BITMAP) preview?.draw(canvas, (pane as? GlassPane)?.glass)
        else canvas.drawBitmap(image, null, imageRect, paint)
        canvas.restore()
    }
}

class StackBackdrop(private vararg val layers: Backdrop) : Backdrop {
    private val versions = IntArray(layers.size)
    private var revision = 0
    override val version: Int
        get() {
            for (i in layers.indices) {
                val current = layers[i].version
                if (versions[i] != current) {
                    versions[i] = current
                    revision++
                }
            }
            return revision
        }

    override fun attach(pane: View) { for (layer in layers) layer.attach(pane) }
    override fun detach(pane: View) { for (layer in layers) layer.detach(pane) }
    override fun draw(canvas: Canvas, pane: View) { for (layer in layers) layer.draw(canvas, pane) }
}
