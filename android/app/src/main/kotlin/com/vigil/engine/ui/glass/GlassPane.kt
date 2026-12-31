package com.vigil.engine.ui.glass

import android.content.Context
import android.content.SharedPreferences
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Matrix
import android.graphics.Outline
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.graphics.Shader
import android.os.Build
import android.view.View
import android.view.ViewOutlineProvider
import android.view.ViewTreeObserver
import android.widget.FrameLayout
import com.vigil.engine.Store
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui

/** Kiểu kính, đơn vị dp. solid: phần sắc phủ thêm vào mức đục người dùng chọn. */
class GlassStyle(val radius: Float, val blur: Float, val saturate: Float, val rim: Float, val bend: Float, val solid: Float, val shadow: Float) {
    companion object {
        val DOCK = GlassStyle(Dim.DOCK_R, 14f, 1.5f, 14f, 20f, -.18f, 12f)
        val MENU_BAR = GlassStyle(0f, 18f, 1.5f, 0f, 0f, -.35f, 0f)
        val MENU = GlassStyle(Dim.MENU_R, 24f, 1.6f, 8f, 10f, .12f, 16f)
        val PANEL = GlassStyle(20f, 26f, 1.6f, 14f, 18f, .05f, 18f)
        val SIDEBAR = GlassStyle(0f, 30f, 1.4f, 0f, 0f, .2f, 0f)
        val TOOLBAR = GlassStyle(0f, 20f, 1.4f, 0f, 0f, .22f, 0f)
        val KNOB = GlassStyle(999f, 2f, 1.3f, 6f, 10f, -.5f, 4f)
    }
}

open class GlassPane(c: Context, val glass: GlassStyle, vararg val behind: Backdrop) :
    FrameLayout(c), ViewTreeObserver.OnPreDrawListener, SharedPreferences.OnSharedPreferenceChangeListener {
    private val source = StackBackdrop(*behind)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val full = RectF()
    private val shape = Path()
    private val inset = RectF()
    private val lastArea = RectF()
    private val global = Matrix()
    private val previous = Matrix()
    private val direction = Matrix()
    private val prefs = Store.prefs(c)
    private var palette = Ui.colors(c)
    private var amount = Ui.glassAmount(c)
    private var light = gradient()
    private val lightBounds = RectF()
    private val line = Ui.dp(c, .5f).coerceAtLeast(1f)
    private val samples = IntArray(12 * 6)
    private val sample = Bitmap.createBitmap(12, 6, Bitmap.Config.ARGB_8888)
    private val sampler = Canvas(sample)
    private var opacity = 255
    private var version = -1
    private var dirty = true
    private var tier = GlassTier.BITMAP
    private val effects = if (Build.VERSION.SDK_INT >= 31) GlassEffects(glass, resources.displayMetrics.density) else null

    var radius = Ui.dp(c, glass.radius)
        set(v) {
            if (field != v) {
                field = v
                invalidateOutline()
                invalidate()
            }
        }

    var area: RectF? = null
        set(v) {
            field = v
            dirty = true
            invalidateOutline()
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
        elevation = Ui.dp(c, glass.shadow)
        clipToOutline = true
        outlineProvider = object : ViewOutlineProvider() {
            override fun getOutline(v: View, outline: Outline) {
                val r = bounds()
                outline.setRoundRect(r.left.toInt(), r.top.toInt(), r.right.toInt(), r.bottom.toInt(), corner(r))
            }
        }
    }

    protected fun bounds() = area ?: full
    protected fun corner(r: RectF) = radius.coerceIn(0f, (minOf(r.width(), r.height()) / 2).coerceAtLeast(0f))

    private fun gradient() = LinearGradient(0f, 0f, 1f, 1f, palette.onAccent, palette.scrim, Shader.TileMode.CLAMP)

    override fun onSharedPreferenceChanged(sharedPreferences: SharedPreferences, key: String?) {
        if (key == null || key == Ui.MODE || key == Ui.ACCENT || key == Ui.GLASS) {
            palette = Ui.colors(context)
            light = gradient()
            lightBounds.setEmpty()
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
            invalidateOutline()
            invalidate()
        }
        return true
    }

    private fun measureTint(r: RectF, level: GlassTier) {
        sample.eraseColor(palette.window)
        sampler.save()
        sampler.scale(sample.width / r.width(), sample.height / r.height())
        sampler.translate(-r.left, -r.top)
        source.draw(sampler, this)
        sampler.restore()
        sample.getPixels(samples, 0, sample.width, 0, 0, sample.width, sample.height)
        if (level != GlassTier.BITMAP) {
            for (i in samples.indices) samples[i] = Contrast.saturate(samples[i], glass.saturate)
        }
        val minimum = ((amount + glass.solid).coerceIn(.08f, 1f) * 255).toInt()
        opacity = Contrast.alpha(palette.text, palette.glass, minimum, samples)
    }

    override fun onDraw(canvas: Canvas) {
        val r = bounds()
        if (r.isEmpty) return
        val k = corner(r)
        val level = GlassTier.current(canvas.isHardwareAccelerated)
        if (dirty || level != tier) measureTint(r, level)
        shape.rewind()
        shape.addRoundRect(r, k, k, Path.Direction.CW)
        canvas.save()
        canvas.clipPath(shape)
        if (Build.VERSION.SDK_INT >= 31 && effects != null && level != GlassTier.BITMAP) {
            effects.draw(canvas, this, source, r, k, press, level, dirty, palette.window)
        } else {
            canvas.drawColor(palette.window)
            source.draw(canvas, this)
        }
        dirty = level != tier
        paint.style = Paint.Style.FILL
        paint.color = palette.glass
        paint.alpha = opacity
        canvas.drawRoundRect(r, k, k, paint)
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 2 * line
        paint.color = palette.scrim
        canvas.drawRoundRect(r, k, k, paint)
        inset.set(r)
        inset.inset(line, line)
        val inner = (k - line).coerceAtLeast(0f)
        if (lightBounds != r) {
            lightBounds.set(r)
            direction.setScale(r.width(), r.height())
            direction.postTranslate(r.left, r.top)
            light.setLocalMatrix(direction)
        }
        paint.shader = light
        paint.alpha = (145 + 110 * press).toInt()
        canvas.drawRoundRect(inset, inner, inner, paint)
        paint.shader = null
        canvas.restore()
    }
}
