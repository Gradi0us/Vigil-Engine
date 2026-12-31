package com.vigil.engine.ui.shell

import android.graphics.drawable.BitmapDrawable
import android.view.Choreographer
import android.view.View
import android.view.ViewTreeObserver
import android.widget.ImageView
import com.vigil.engine.DesktopActivity
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.motion.Spring
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.*

/** Ảnh bay trên cả cửa sổ và vùng cắt của dải cuộn. Điểm nắm cố định theo ảnh. */
internal class IconFlight(private val a: DesktopActivity) : Choreographer.FrameCallback,
    ViewTreeObserver.OnPreDrawListener {
    private val host get() = a.apps.root
    private val icon = ImageView(a)
    private val hint = label(a, Type.SECTION, 600)
    private val x = Spring(Springs.DOCK.response, 1f)
    private val y = Spring(Springs.DOCK.response, 1f)
    private val scale = Spring(Springs.DOCK.response, 1f)
    private val location = IntArray(2)
    private val origin = IntArray(2)
    private val clock = Choreographer.getInstance()
    private var source: ImageView? = null
    private var destination: ImageView? = null
    private var last = 0L
    private var velocityX = 0f
    private var velocityY = 0f
    private var calm = false
    private var offsetX = 0f
    private var offsetY = 0f

    fun begin(view: ImageView, downX: Float, downY: Float) {
        clear()
        source = view
        calm = Ui.calm(a)
        host.getLocationInWindow(origin)
        view.getLocationInWindow(location)
        val side = view.width
        offsetX = (downX - location[0] + origin[0]) / view.scaleX
        offsetY = (downY - location[1] + origin[1]) / view.scaleY
        icon.setImageBitmap((view.drawable as? BitmapDrawable)?.bitmap)
        icon.layout(0, 0, side, side)
        icon.pivotX = offsetX
        icon.pivotY = offsetY
        icon.scaleX = if (calm) 1f else 1.08f
        icon.scaleY = icon.scaleX
        hint.text = t("Bỏ ghim", "Unpin")
        hint.background = hint.rounded(Ui.colors(a).window, Dim.MENU_R)
        hint.setTextColor(Ui.colors(a).text)
        hint.setPadding(hint.px(Dim.GAP), hint.px(Dim.SPACE), hint.px(Dim.GAP), hint.px(Dim.SPACE))
        hint.measure(0, 0)
        hint.layout(0, 0, hint.measuredWidth, hint.measuredHeight)
        host.overlay.add(icon)
        host.overlay.add(hint)
        view.alpha = 0f
    }

    fun move(px: Float, py: Float, unpin: Boolean) {
        icon.translationX = px - offsetX
        icon.translationY = py - offsetY
        hint.alpha = if (unpin) 1f else 0f
        if (!unpin) return
        hint.translationX = (px - hint.width / 2).coerceIn(0f, (host.width - hint.width).coerceAtLeast(0).toFloat())
        val top = icon.translationY - hint.height * 1.25f
        hint.translationY = if (top > 0f) top else icon.translationY + icon.height * 1.15f
    }

    fun land(target: ImageView?, vx: Float, vy: Float) {
        hint.alpha = 0f
        if (calm || target == null || !host.isAttachedToWindow) { clear(); return }
        destination = target
        target.alpha = 0f
        velocityX = vx
        velocityY = vy
        // Đợi lưới và Dock bố trí lại sau khi lưu.
        host.viewTreeObserver.addOnPreDrawListener(this)
        host.invalidate()
    }

    override fun onPreDraw(): Boolean {
        host.viewTreeObserver.removeOnPreDrawListener(this)
        val target = destination ?: return true
        if (!target.isAttachedToWindow || target.width == 0 || !target.isShown) { clear(); return true }
        target.getLocationInWindow(location)
        host.getLocationInWindow(origin)
        val end = target.width.toFloat() / icon.width
        val limit = icon.width * 10f
        x.snap(icon.translationX)
        y.snap(icon.translationY)
        scale.snap(icon.scaleX)
        val parent = target.parent as? DockCell
        // Bỏ phần phóng và dịch tạm của ô khi lò xo Dock còn đang thu về.
        val adjustX = if (parent == null) 0f else parent.translationX + target.pivotX * (1f - target.scaleX)
        val adjustY = if (parent == null) 0f else target.translationY + target.pivotY * (1f - target.scaleY)
        x.to(location[0] - origin[0] - adjustX + offsetX * (end - 1f), velocityX.coerceIn(-limit, limit))
        y.to(location[1] - origin[1] - adjustY + offsetY * (end - 1f), velocityY.coerceIn(-limit, limit))
        scale.to(end)
        last = System.nanoTime()
        clock.postFrameCallback(this)
        return true
    }

    override fun doFrame(frameTimeNanos: Long) {
        val dt = (frameTimeNanos - last).coerceAtLeast(0L) * 1e-9
        last = frameTimeNanos
        x.advance(dt)
        y.advance(dt)
        scale.advance(dt)
        icon.translationX = x.value
        icon.translationY = y.value
        icon.scaleX = scale.value
        icon.scaleY = scale.value
        if (x.running || y.running || scale.running) clock.postFrameCallback(this) else clear()
    }

    fun clear() {
        if (source == null) return
        clock.removeFrameCallback(this)
        if (host.viewTreeObserver.isAlive) host.viewTreeObserver.removeOnPreDrawListener(this)
        host.overlay.remove(icon)
        host.overlay.remove(hint)
        icon.setImageDrawable(null)
        source?.alpha = 1f
        destination?.alpha = 1f
        source = null
        destination = null
    }
}
