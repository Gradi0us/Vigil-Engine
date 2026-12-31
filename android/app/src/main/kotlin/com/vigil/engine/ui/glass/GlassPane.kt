package com.vigil.engine.ui.glass

import android.content.Context
import android.content.SharedPreferences
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.os.Build
import android.view.ViewTreeObserver
import android.widget.FrameLayout
import com.vigil.engine.Store
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Palette
import com.vigil.engine.ui.theme.Ui

/** Thông số quang học tính theo dp. Chỉ tăng độ đục vì tương phản khi có chữ. */
class GlassStyle(
    val radius: Float, val blur: Float, val saturate: Float, val rim: Float,
    val bend: Float, val solid: Float, val shadow: Float, val text: Boolean = true
) {
    internal val scale = if (blur <= 10f) .5f else .25f

    internal fun opacity(amount: Float): Int {
        // Giữ hai đầu của thanh chỉnh. Mức mặc định 62% chỉ phủ nhẹ.
        val v = amount.coerceIn(0f, 1f)
        return (255 * v * (1 + solid * (1 - v * v * v))).toInt().coerceIn(0, 255)
    }

    companion object {
        val DOCK = GlassStyle(Dim.DOCK_R, 3.5f, 1.72f, Dim.DOCK_R, 38f, -1f, Dim.WINDOW_R, false)
        val MENU_BAR = GlassStyle(0f, 0f, 1f, 0f, 0f, -1f, 0f)
        val MENU = GlassStyle(Dim.MENU_R, 9f, 1.55f, Dim.WINDOW_R, 28f, -.68f, Dim.DOCK_R)
        val PANEL = GlassStyle(Dim.HIT / 2, 8f, 1.6f, Dim.HIT / 2, 34f, -.8f, Dim.DOCK_R)
        val SIDEBAR = GlassStyle(0f, 24f, 1.5f, 0f, 0f, -.55f, 0f)
        val TOOLBAR = GlassStyle(0f, 10f, 1.5f, 0f, 0f, -.65f, 0f)
        val KNOB = GlassStyle(Dim.HIT, 2f, 1.65f, Dim.LIGHT_GAP, Dim.MENU_R, -1f, Dim.LIGHT_GAP / 2, false)
    }
}

open class GlassPane(c: Context, val glass: GlassStyle, vararg val behind: Backdrop) :
    FrameLayout(c), ViewTreeObserver.OnPreDrawListener, SharedPreferences.OnSharedPreferenceChangeListener {
    private val source = StackBackdrop(*behind)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val full = RectF()
    private val shape = Path()
    private val lastArea = RectF()
    private val global = Matrix()
    private val previous = Matrix()
    private val prefs = Store.prefs(c)
    private var palette = Ui.colors(c)
    private var amount = Ui.glassAmount(c)
    private val finish = GlassFinish(glass, palette, resources.displayMetrics.density)
    private val probe = if (glass.text) TintProbe() else null
    private var opacity = 255
    private var version = -1
    private var dirty = true
    private var tier = GlassTier.BITMAP
    private val effects = if (Build.VERSION.SDK_INT >= 31 && glass.blur > 0f)
        GlassEffects(glass, resources.displayMetrics.density) else null

    var radius = Ui.dp(c, glass.radius)
        set(v) {
            if (field != v) {
                field = v
                invalidate()
            }
        }

    var area: RectF? = null
        set(v) {
            field = v
            dirty = true
            invalidate()
        }

    var press = 0f
        set(v) {
            val next = v.coerceIn(0f, 1f)
            if (field != next) {
                field = next
                invalidate()
            }
        }

    /** Cho phép xem trước độ đục mà không ghi cài đặt. */
    internal fun previewAmount(value: Float) {
        amount = value.coerceIn(0f, 1f)
        dirty = true
        invalidate()
    }

    init {
        setWillNotDraw(false)
    }

    protected fun bounds() = area ?: full
    protected fun corner(r: RectF) = radius.coerceIn(0f, (minOf(r.width(), r.height()) / 2).coerceAtLeast(0f))

    override fun onSharedPreferenceChanged(sharedPreferences: SharedPreferences, key: String?) {
        if (key == null || key == Ui.MODE || key == Ui.ACCENT || key == Ui.GLASS) {
            val next = Ui.colors(context)
            if (next !== palette) {
                palette = next
                finish.update(next)
            }
            previewAmount(Ui.glassAmount(context))
        }
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        source.attach(this)
        prefs.registerOnSharedPreferenceChangeListener(this)
        viewTreeObserver.addOnPreDrawListener(this)
        onSharedPreferenceChanged(prefs, null)
    }

    override fun onDetachedFromWindow() {
        source.detach(this)
        prefs.unregisterOnSharedPreferenceChangeListener(this)
        viewTreeObserver.removeOnPreDrawListener(this)
        if (Build.VERSION.SDK_INT >= 31) effects?.release()
        super.onDetachedFromWindow()
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        full.set(0f, 0f, w.toFloat(), h.toFloat())
        dirty = true
    }

    override fun onPreDraw(): Boolean {
        global.reset()
        transformMatrixToGlobal(global)
        val current = source.version
        val level = GlassTier.current(isHardwareAccelerated)
        val r = bounds()
        if (version != current || previous != global || tier != level || lastArea != r) {
            previous.set(global)
            version = current
            tier = level
            lastArea.set(r)
            dirty = true
            invalidate()
        }
        return true
    }

    private fun measureTint(r: RectF) {
        val minimum = glass.opacity(amount)
        opacity = if (probe == null || minimum == 255) minimum
        else probe.measure(this, source, r, palette, minimum)
    }

    private class TintProbe {
        private val samples = IntArray(12 * 6)
        private val sample = Bitmap.createBitmap(12, 6, Bitmap.Config.ARGB_8888)
        private val sampler = Canvas(sample)

        fun measure(pane: GlassPane, source: Backdrop, r: RectF, palette: Palette, minimum: Int): Int {
            sample.eraseColor(palette.window)
            sampler.save()
            sampler.scale(sample.width / r.width(), sample.height / r.height())
            sampler.translate(-r.left, -r.top)
            source.draw(sampler, pane)
            sampler.restore()
            sample.getPixels(samples, 0, sample.width, 0, 0, sample.width, sample.height)
            return Contrast.alpha(palette.text, palette.glass, minimum, samples)
        }
    }

    // Vẽ bóng cùng lượt với kính để giữ thứ tự con. Cắt cả nội dung và lớp tiêu điểm.
    override fun draw(canvas: Canvas) {
        val r = bounds()
        if (r.isEmpty) return
        val k = corner(r)
        finish.shadow(canvas, r, k)
        canvas.save()
        if (k > 0f) {
            shape.rewind()
            shape.addRoundRect(r, k, k, Path.Direction.CW)
            canvas.clipPath(shape)
        } else canvas.clipRect(r)
        super.draw(canvas)
        canvas.restore()
    }

    override fun onDraw(canvas: Canvas) {
        val r = bounds()
        if (r.isEmpty) return
        val k = corner(r)
        val level = GlassTier.current(canvas.isHardwareAccelerated)
        if (dirty || level != tier) measureTint(r)
        val refresh = dirty
        dirty = level != tier
        if (glass === GlassStyle.MENU_BAR) {
            finish.bar(canvas, r, opacity)
            return
        }
        paint.color = palette.glass
        paint.alpha = opacity
        if (Build.VERSION.SDK_INT >= 31 && effects != null && level != GlassTier.BITMAP) {
            if (effects.draw(canvas, this, source, r, k, press, level, refresh, palette.window, paint)) return
        } else {
            canvas.drawColor(palette.window)
            source.draw(canvas, this)
        }
        canvas.drawRect(r, paint)
        finish.reflect(canvas, r, k, press)
    }
}
