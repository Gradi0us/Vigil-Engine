package com.vigil.engine

import android.animation.ValueAnimator
import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.content.res.ColorStateList
import android.view.View
import android.view.animation.PathInterpolator
import java.util.Calendar
import java.util.Locale
import kotlin.math.cos
import kotlin.math.min
import kotlin.math.sin

/** Màu, nhịp và hình dùng chung của màn hình nền. Màu lấy từ biểu tượng nhà Vigil. */
object Look {
    const val INK = 0xFF0B0D0F.toInt()       // nền
    const val PANEL = 0xF5161B1E.toInt()     // tấm nổi
    const val LINE = 0x1FFFFFFF
    const val PRESS = 0x24FFFFFF
    const val TEXT = 0xFFECEEEE.toInt()
    const val DIM = 0xFFC3CCD2.toInt()
    const val TEAL = 0xFF3DC2AE.toInt()
    const val RED = 0xFFF0736A.toInt()
    val OUT = PathInterpolator(.23f, 1f, .32f, 1f)
    val BOTH = PathInterpolator(.77f, 0f, .175f, 1f)
    fun round(color: Int, r: Float, line: Int = 0, wide: Int = 1) = GradientDrawable().apply { setColor(color); cornerRadius = r; if (line != 0) setStroke(wide, line) }
    fun press(r: Float, under: Drawable? = null) = RippleDrawable(ColorStateList.valueOf(PRESS), under, round(-1, r))
    @Volatile private var language = "system"
    @JvmStatic fun initLanguage(c: android.content.Context) { language = Store.language(c) }
    @JvmStatic fun vi() = when (language) {
        "vi" -> true
        "en" -> false
        else -> android.content.res.Resources.getSystem().configuration.locales[0].language == "vi"
    }
    fun locale() = if (vi()) Locale("vi", "VN") else Locale.ENGLISH
    @JvmStatic fun t(vi: String, en: String) = if (vi()) vi else en

    /** Dấu Vigil trong khung 80 x 80, vẽ dở được: ring 0..1 là phần vòng đã quét, dot là độ lớn của chấm, stack là ba lớp rơi vào chỗ. */
    fun mark(c: Canvas, p: Paint, cx: Float, cy: Float, size: Float, ring: Float = 1f, dot: Float = 1f, stack: Float = 1f, teal: Int = TEAL, white: Int = TEXT) {
        val u = size / 80f * 1.3f; val r = 20f * u
        p.shader = null; p.style = Paint.Style.STROKE; p.strokeCap = Paint.Cap.ROUND; p.strokeJoin = Paint.Join.ROUND
        if (ring > 0) { p.color = teal; p.strokeWidth = 7 * u; c.drawArc(cx - r, cy - r, cx + r, cy + r, -30f, 310f * ring, false, p) }
        val a = Math.toRadians(-55.0)
        if (dot > 0) { p.style = Paint.Style.FILL; p.color = white; c.drawCircle(cx + r * cos(a).toFloat(), cy + r * sin(a).toFloat(), 5 * u * dot, p); p.style = Paint.Style.STROKE }
        p.strokeWidth = 2.5f * u; val path = Path()
        for (i in 0..2) { // lớp dưới tới trước
            val k = ((stack * 1.6f - (2 - i) * .3f)).coerceIn(0f, 1f); if (k <= 0) continue
            val y = cy + floatArrayOf(-8.8f, .3f, 5f)[i] * u - (1 - k) * 9 * u; path.reset()
            if (i == 0) { path.moveTo(cx, y); path.lineTo(cx + 8.4f * u, y + 4.4f * u); path.lineTo(cx, y + 8.8f * u); path.lineTo(cx - 8.4f * u, y + 4.4f * u); path.close() }
            else { path.moveTo(cx - 8.4f * u, y); path.lineTo(cx, y + 4.4f * u); path.lineTo(cx + 8.4f * u, y) }
            p.color = white; p.alpha = (k * 255).toInt(); c.drawPath(path, p)
        }
        p.alpha = 255
    }

}

/** Hình nền, ẩn khi có cửa sổ vì khi đó engine tự ghép bản của nó. */
class WallView(c: Context) : View(c) {
    private val p = Paint(Paint.FILTER_BITMAP_FLAG or Paint.DITHER_FLAG); private val to = RectF()
    var picture: Bitmap? = null; set(b) { field = b; invalidate() }
    override fun onDraw(c: Canvas) { val b = picture ?: return; to.set(0f, 0f, width.toFloat(), height.toFloat()); c.drawBitmap(b, null, to, p) }
}

/** Ba vòng: pin, bộ nhớ, ổ C:. */
class Rings(c: Context) : View(c) {
    private val p = Paint(Paint.ANTI_ALIAS_FLAG); private val d = resources.displayMetrics.density; private val part = FloatArray(3)
    private val names = arrayOf("", "RAM", "")
    private val hue = intArrayOf(0xFF6BE58A.toInt(), 0xFF5AD8F0.toInt(), 0xFFFFC163.toInt())
    fun read(c: Context) {
        part[0] = c.getSystemService(android.os.BatteryManager::class.java).getIntProperty(android.os.BatteryManager.BATTERY_PROPERTY_CAPACITY).coerceIn(0, 100) / 100f
        val m = android.app.ActivityManager.MemoryInfo().also { c.getSystemService(android.app.ActivityManager::class.java).getMemoryInfo(it) }; part[1] = 1 - m.availMem.toFloat() / m.totalMem
        val s = android.os.StatFs(c.filesDir.path); part[2] = 1 - s.availableBytes.toFloat() / s.totalBytes
        names[0] = Look.t("Pin", "Battery")
        names[2] = Look.t("Ổ C:", "Drive C:")
        contentDescription = names.indices.joinToString { "${names[it]} ${(part[it] * 100).toInt()}%" }; invalidate()
    }
    override fun onDraw(c: Canvas) {
        val r = 20 * d
        for (i in 0..2) { val x = width * (i * 2 + 1) / 6f; val y = height * .43f
            p.style = Paint.Style.STROKE; p.strokeWidth = 5 * d; p.strokeCap = Paint.Cap.ROUND; p.color = 0x38FFFFFF; c.drawCircle(x, y, r, p); p.color = hue[i]; c.drawArc(x - r, y - r, x + r, y + r, -90f, 360 * part[i], false, p)
            p.style = Paint.Style.FILL; p.textAlign = Paint.Align.CENTER; p.color = -1; p.typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL); p.textSize = 12.5f * d; c.drawText("${(part[i] * 100).toInt()}", x, y + 4.5f * d, p)
            p.textSize = 11 * d; p.color = 0xD9FFFFFF.toInt(); c.drawText(names[i], x, y + r + 15 * d, p) }
    }
}

/** Nút đỏ đóng cửa sổ. */
class CloseDot(c: Context, label: String) : View(c) {
    private val p = Paint(Paint.ANTI_ALIAS_FLAG); private val d = resources.displayMetrics.density
    init { contentDescription = label; isClickable = true }
    override fun drawableStateChanged() { super.drawableStateChanged(); invalidate() }
    override fun onDraw(c: Canvas) {
        val x = width / 2f + 2 * d; val y = height / 2f; val r = 7.5f * d; p.style = Paint.Style.FILL; p.color = if (isPressed) 0xFFC9443C.toInt() else 0xFFFF5F57.toInt(); c.drawCircle(x, y, r, p)
        p.style = Paint.Style.STROKE; p.strokeWidth = 1.4f * d; p.strokeCap = Paint.Cap.ROUND; p.color = 0x99500000.toInt(); val k = 2.7f * d; c.drawLine(x - k, y - k, x + k, y + k, p); c.drawLine(x + k, y - k, x - k, y + k, p)
    }
}

/** Nút hình vẽ nét, cùng độ dày. */
class Glyph(c: Context, private val kind: Kind, label: String) : View(c) {
    enum class Kind { START, FILES, KEYS, WINDOWS, BACK, GEAR, POWER, PLUS, CLOSE, FOLDER, FILE, FIND }
    private val p = Paint(Paint.ANTI_ALIAS_FLAG)
    var tint = Look.TEXT; set(v) { field = v; invalidate() }
    init { contentDescription = label; isClickable = true; background = Look.press(12 * resources.displayMetrics.density) }
    override fun onDraw(c: Canvas) {
        val s = min(width, height).toFloat(); val x = width / 2f; val y = height / 2f
        if (kind == Kind.START) { Look.mark(c, p, x, y, s * .92f); return }
        val u = resources.displayMetrics.density * if (s < 40 * resources.displayMetrics.density) .85f else 1f
        p.style = Paint.Style.STROKE; p.strokeWidth = 1.9f * u; p.strokeCap = Paint.Cap.ROUND; p.strokeJoin = Paint.Join.ROUND; p.color = tint
        fun l(vararg v: Float) { val q = Path(); q.moveTo(x + v[0] * u, y + v[1] * u); for (i in 2 until v.size step 2) q.lineTo(x + v[i] * u, y + v[i + 1] * u); c.drawPath(q, p) }
        fun r(a: Float, b: Float, d: Float, e: Float, k: Float) = c.drawRoundRect(x + a * u, y + b * u, x + d * u, y + e * u, k * u, k * u, p)
        when (kind) {
            Kind.FILES, Kind.FOLDER -> l(-9f, 6f, -9f, -7f, -3f, -7f, -1f, -4f, 9f, -4f, 9f, 7f, -9f, 7f, -9f, 5f)
            Kind.KEYS -> { r(-11f, -7f, 11f, 7f, 2.5f); for (i in -2..2) l(i * 3.7f, -2.5f, i * 3.7f + .1f, -2.5f); l(-5f, 3f, 5f, 3f) }
            Kind.WINDOWS -> { r(-9f, -5f, 5f, 8f, 2f); l(-4f, -8.5f, 9f, -8.5f, 9f, 3.5f) }
            Kind.BACK -> l(3f, -7f, -4f, 0f, 3f, 7f)
            Kind.FIND -> { c.drawCircle(x - 1.5f * u, y - 1.5f * u, 6 * u, p); l(3.2f, 3.2f, 7.5f, 7.5f) }
            Kind.PLUS -> { l(-7f, 0f, 7f, 0f); l(0f, -7f, 0f, 7f) }
            Kind.CLOSE -> { l(-6f, -6f, 6f, 6f); l(6f, -6f, -6f, 6f) }
            Kind.GEAR -> { l(-9f, -5f, 9f, -5f); l(-9f, 5f, 9f, 5f); p.style = Paint.Style.FILL; c.drawCircle(x + 3 * u, y - 5 * u, 3.2f * u, p); c.drawCircle(x - 3 * u, y + 5 * u, 3.2f * u, p) }
            Kind.POWER -> { c.drawArc(x - 8 * u, y - 7 * u, x + 8 * u, y + 9 * u, -60f, 300f, false, p); l(0f, -9f, 0f, -1f) }
            Kind.FILE -> { l(-6f, -9f, 2f, -9f, 7f, -4f, 7f, 9f, -6f, 9f, -6f, -9f); l(2f, -9f, 2f, -4f, 7f, -4f) }
            else -> {}
        }
    }
    private var held = false
    override fun drawableStateChanged() { super.drawableStateChanged(); if (isPressed != held) { held = isPressed; animate().scaleX(if (held) .94f else 1f).scaleY(if (held) .94f else 1f).setDuration(140).setInterpolator(Look.OUT) } }
}

/** Logo dựng lên, sáng quét qua, rồi thu về đúng nút Start. Engine nạp song song phía sau; chạm để bỏ qua. */
class BootView(c: Context, private val home: () -> FloatArray?, private val done: () -> Unit) : View(c) { // home: tâm x, y và cỡ của nút Start
    private val p = Paint(Paint.ANTI_ALIAS_FLAG); private var at = 0f; private var over = false
    private val run = ValueAnimator.ofFloat(0f, 1.15f).apply { duration = 1150; interpolator = null; addUpdateListener { at = it.animatedValue as Float; invalidate(); if (at >= 1.15f) leave() } }
    init { isClickable = true; setOnClickListener { if (at < .8f) { run.setCurrentFraction(.8f / 1.15f) } } }
    override fun onAttachedToWindow() { super.onAttachedToWindow(); if (ValueAnimator.areAnimatorsEnabled()) run.start() else post { animate().alpha(0f).setDuration(200).withEndAction { leave() } } }
    override fun onDetachedFromWindow() { run.cancel(); super.onDetachedFromWindow() }
    private fun leave() { if (!over) { over = true; done() } }
    private fun part(from: Float, to: Float) = ((at - from) / (to - from)).coerceIn(0f, 1f)
    override fun onDraw(c: Canvas) {
        val still = !ValueAnimator.areAnimatorsEnabled()
        val fly = Look.BOTH.getInterpolation(part(.8f, 1.15f)); val to = home()
        c.drawColor(Look.INK and 0xffffff or (((1 - part(.88f, 1.12f)) * 255).toInt() shl 24))
        val x0 = width / 2f; val y0 = height / 2f; val s0 = height * .42f
        val x = if (to == null) x0 else x0 + (to[0] - x0) * fly; val y = if (to == null) y0 else y0 + (to[1] - y0) * fly; val s = if (to == null) s0 else s0 + (to[2] * .92f - s0) * fly
        if (still) { Look.mark(c, p, x0, y0, s0); return }
        val pop = part(.36f, .56f).let { Look.OUT.getInterpolation(it) * (1 + .25f * sin(it * Math.PI).toFloat()) }
        Look.mark(c, p, x, y, s, Look.BOTH.getInterpolation(part(0f, .45f)), pop, Look.OUT.getInterpolation(part(.22f, .66f)))
        val shine = part(.52f, .8f)
        if (shine > 0 && shine < 1) { // sáng chỉ nằm trên nét của dấu
            val k = x - s + 2 * s * shine; val layer = c.saveLayer(x - s, y - s, x + s, y + s, null)
            Look.mark(c, p, x, y, s, 1f, 1f, 1f, -1, -1)
            val q = Paint(); q.shader = LinearGradient(k - s * .18f, y - s * .1f, k + s * .18f, y + s * .1f, intArrayOf(0, 0xB0FFFFFF.toInt(), 0), null, Shader.TileMode.CLAMP)
            q.xfermode = android.graphics.PorterDuffXfermode(android.graphics.PorterDuff.Mode.DST_IN); c.drawRect(x - s, y - s, x + s, y + s, q); c.restoreToCount(layer)
        }
    }
}
