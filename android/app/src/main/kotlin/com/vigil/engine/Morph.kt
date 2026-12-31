package com.vigil.engine

import android.graphics.Bitmap
import android.graphics.Outline
import android.graphics.RectF
import android.view.View
import android.view.ViewGroup
import android.view.ViewOutlineProvider
import android.widget.FrameLayout
import android.widget.ImageView
import kotlin.math.max
import kotlin.math.min

/**
 * Một tấm bung ra từ biểu tượng và thu về đúng biểu tượng đó. Khung đi từ hình vuông của biểu tượng tới khung cuối; nội dung phóng đều, phần dư bị cắt,
 * ảnh biểu tượng nằm trên và tan dần. Chỉ có một con số chạy bằng lò xo nên đổi chiều giữa chừng vẫn liền mạch.
 */
class Morph(private val box: FrameLayout, val v: View, private var to: RectF, private val round: Float, private val glass: Glass?, icon: Bitmap?, private val source: () -> View?, private val side: ((Float) -> Unit)? = null) {
    private val home = RectF(to); private var from = RectF(); private val now = RectF()
    private val ghost = icon?.let { b -> ImageView(box.context).apply { setImageBitmap(b); elevation = v.elevation + 1; outlineProvider = null } }
    private val cut = floatArrayOf(0f, 0f, 0f, 0f, 0f) // khung thấy được trong toạ độ của tấm, rồi độ bo
    private val grow = Spring(v, .42f, .86f) { put(it) }; private val back = Spring(v, .36f) { put(it) }
    private var p = 0f; private var retargeted = false; private var plain = false
    var closing = false; private set
    var gone = false; private set

    init {
        if (glass == null) { v.outlineProvider = object : ViewOutlineProvider() { override fun getOutline(x: View, o: Outline) = roundedOutline(o, cut[0].toInt(), cut[2].toInt(), cut[3].toInt(), cut[4]) }; v.clipToOutline = true }
        v.pivotX = 0f; v.pivotY = 0f
    }
    /** v đã nằm trong box, đặt ở góc trên trái của khung cuối. */
    fun open(done: () -> Unit = {}) {
        val s = source(); val r = s?.let { seen(it, box) }
        if (r != null) from = r else { plain = true; from = RectF(to).apply { inset(width() * .06f, height() * .06f); offset(0f, height() * .06f) } }
        ghost?.let { box.addView(it, FrameLayout.LayoutParams(max(1, from.width().toInt()), max(1, from.height().toInt()))); it.pivotX = 0f; it.pivotY = 0f; it.visibility = if (plain) View.INVISIBLE else View.VISIBLE }
        hide(true); grow.jump(0f); grow.go(1f) { hide(false); done() }
    }
    /** Đang mở sẵn ở khung cuối, dùng khi chỉ cần chiều thu về. */
    fun settled() {
        plain = source() == null
        from = source()?.let { rest(it, box) } ?: RectF(to).apply { inset(width() * .06f, height() * .06f) }
        ghost?.let { box.addView(it, FrameLayout.LayoutParams(max(1, from.width().toInt()), max(1, from.height().toInt()))); it.pivotX = 0f; it.pivotY = 0f }
        grow.jump(1f)
    }
    fun close(done: () -> Unit = {}) {
        if (closing || gone) return
        closing = true; val speed = grow.halt(); hide(true); back.jump(p); back.go(0f, min(speed, 0f)) { drop(); done() }
    }
    /** Đang thu mà người dùng gọi lại: đi ngược từ đúng chỗ đang đứng. */
    fun reopen() { if (!closing || gone) return; closing = false; val speed = back.halt(); grow.jump(p); grow.go(1f, speed) { hide(false) } }
    /** Cửa sổ thật hiện ở chỗ khác chỗ đoán: trượt sang khung đó. */
    fun aim(r: RectF, done: () -> Unit) {
        if (closing || gone) return
        from = RectF(now); to = RectF(r); retargeted = true; hide(false); ghost?.visibility = View.INVISIBLE; near = done; grow.jump(0f); grow.go(1f, 0f) { near?.invoke(); near = null }
    }
    fun fade() { if (gone || closing) return; closing = true; grow.halt(); hide(false); v.animate().alpha(0f).setDuration(140).withEndAction { drop() } }
    fun releaseIcon() { ghost?.setImageDrawable(null) }
    fun drop() { if (gone) return; gone = true; side?.invoke(0f); grow.halt(); back.halt(); hide(false); (v.parent as? ViewGroup)?.removeView(v); ghost?.let { box.removeView(it) } }
    private var near: (() -> Unit)? = null // gọi khi mắt thường đã thấy là tới nơi, không chờ lò xo tắt hẳn
    private var hidden: View? = null
    private fun hide(on: Boolean) { if (plain) return; hidden?.visibility = View.VISIBLE; hidden = null; if (on && !retargeted) hidden = source()?.also { it.visibility = View.INVISIBLE } }

    private fun put(k: Float) {
        if (home.width() <= 0f || home.height() <= 0f) return
        p = k
        if (closing && !retargeted) source()?.let { s -> if (s.width > 0) { rest(s, box)?.let { from = it }; if (hidden !== s) hide(true) } }
        fun mix(a: Float, b: Float) = a + (b - a) * k
        now.set(mix(from.left, to.left), mix(from.top, to.top), mix(from.right, to.right), mix(from.bottom, to.bottom))
        val w = home.width(); val h = home.height(); val s = max(.001f, max(now.width() / w, now.height() / h)); val gap = max(0f, (w - now.width() / s) / 2)
        v.scaleX = s; v.scaleY = s; v.translationX = now.left - home.left - gap * s; v.translationY = now.top - home.top
        cut[0] = gap; cut[2] = w - gap; cut[3] = min(h, now.height() / s); cut[4] = max(0f, if (retargeted) round else (if (plain) round else from.width() * .27f).let { val z = k.coerceIn(0f, 1f); if (round > 0) it + (round - it) * z else min(from.width() * .6f, it * (1 + z * 1.4f)) * min(1f, (1 - z) / .06f) }) / s
        if (glass != null) glass.frame(gap, gap, cut[3], cut[4], s) else v.invalidateOutline()
        if (!retargeted) {
            v.alpha = if (plain) k.coerceIn(0f, 1f) else (k / .12f).coerceIn(0f, 1f)
            ghost?.let { g -> if (!plain && g.layoutParams.width > 0) { val z = min(now.width(), now.height()) / g.layoutParams.width; g.scaleX = z; g.scaleY = z; g.translationX = now.centerX() - g.layoutParams.width * z / 2; g.translationY = now.centerY() - g.layoutParams.height * z / 2; g.alpha = 1 - ((k - .06f) / .3f).coerceIn(0f, 1f) } }
        }
        if (!closing && k > .55f && hidden != null) hide(false)
        side?.invoke(k)
        if (retargeted && k > .97f) near?.also { near = null }?.invoke()
    }
    companion object {
        /** Chỗ đang thấy, tính cả đang phồng hay đang trượt. */
        fun seen(v: View, box: View): RectF? { if (v.width == 0 || !v.isAttachedToWindow) return null; val a = IntArray(2); val b = IntArray(2); v.getLocationInWindow(a); box.getLocationInWindow(b); var z = 1f; var x: View? = v; while (x != null && x !== box) { z *= x.scaleX; x = x.parent as? View }; val l = (a[0] - b[0]).toFloat(); val t = (a[1] - b[1]).toFloat(); return RectF(l, t, l + v.width * z, t + v.height * z) }
        /** Chỗ nằm yên: bỏ qua mọi chuyển động đang chạy. */
        fun rest(v: View, box: View): RectF? { if (v.width == 0) return null; var x = 0f; var y = 0f; var q: View = v; while (q !== box) { x += q.left; y += q.top; q = q.parent as? View ?: return null; x -= q.scrollX; y -= q.scrollY }; return RectF(x, y, x + v.width, y + v.height) }
    }
}

internal fun roundedOutline(out: Outline, left: Int, right: Int, height: Int, radius: Float) {
    if (right <= left || height <= 0) out.setEmpty()
    else out.setRoundRect(left, 0, right, height, radius.coerceIn(0f, min(right - left, height) / 2f))
}
