package com.vigil.engine

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapShader
import android.graphics.Canvas
import android.graphics.ColorFilter
import android.graphics.LinearGradient
import android.graphics.Matrix
import android.graphics.Outline
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.RectF
import android.graphics.RuntimeShader
import android.graphics.Shader
import android.graphics.drawable.Drawable
import android.os.Build
import android.view.View
import android.view.ViewOutlineProvider
import android.view.ViewTreeObserver
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

/** Hình nền của Vigil: những lớp lụa chồng nhau, tính một lần từ công thức nên không tốn chỗ trong gói cài. */
object Wall {
    private class Layer(val base: Float, val a: Float, val f: Float, val p: Float, val a2: Float, val f2: Float, val p2: Float, val hi: Int, val lo: Int)
    private val layers = arrayOf(
        Layer(.30f, .13f, 2.70f, .3f, .050f, 5.27f, 1.0f, 0x6E5BE8, 0x1E2A86), Layer(.44f, .16f, 2.20f, 2.2f, .050f, 4.59f, .2f, 0x3F8DF2, 0x17307F),
        Layer(.60f, .15f, 2.50f, 4.1f, .045f, 5.61f, 2.1f, 0x35D6C4, 0x0C5A78), Layer(.76f, .12f, 3.00f, .9f, .040f, 4.93f, .4f, 0x1FA695, 0x073A4F), Layer(.93f, .10f, 2.40f, 3.0f, .040f, 5.78f, 1.5f, 0x0F5F6B, 0x04202F))


    /** Gọi ở luồng nền. Vẽ ở cỡ vừa rồi phóng lên: hình toàn đường cong mềm nên không thấy khác. */
    @Synchronized fun make(w: Int, h: Int): Bitmap? {
        val bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.RGB_565)
        val px = IntArray(w); val c = FloatArray(3); val aspect = w.toFloat() / h
        fun to(rgb: Int, t: Float) { for (i in 0..2) c[i] += ((rgb shr (16 - 8 * i) and 255) / 255f - c[i]) * t }
        val edge = Array(layers.size) { FloatArray(w) }; val slant = Array(layers.size) { FloatArray(w) }
        for ((n, l) in layers.withIndex()) for (i in 0 until w) { val x = (i + .5f) / h; edge[n][i] = l.base + l.a * sin(x * l.f + l.p) + l.a2 * sin(x * l.f2 + l.p2); slant[n][i] = l.a * l.f * cos(x * l.f + l.p) + l.a2 * l.f2 * cos(x * l.f2 + l.p2) }
        var grain = 1
        for (j in 0 until h) {
            if (Thread.currentThread().isInterrupted) return null
            val y = (j + .5f) / h
            for (i in 0 until w) { val x = (i + .5f) / h
                val t = (y * .75f + x / aspect * .35f).coerceIn(0f, 1f) * 1.7f
                c[0] = .063f; c[1] = .098f; c[2] = .353f; to(0x5A3FC0, min(1f, t)); to(0xFF9A7A, (t - .55f).coerceIn(0f, 1f).pow(1.2f))
                val gx = x - aspect * .74f; val gy = y - .14f; to(0xFFC9A3, .85f * exp(-(gx * gx * 1.3f + gy * gy * 3.2f) * 2.2f))
                for ((n, l) in layers.withIndex()) {
                    val s = slant[n][i]; val d = (y - edge[n][i]) / sqrt(1 + s * s)
                    if (d < -.45f) continue
                    if (d < 0) { val k = 1 - (if (n == 0) .22f else .40f) * exp(d * 13); c[0] *= k; c[1] *= k; c[2] *= k }
                    val m = (d * h + .5f).coerceIn(0f, 1f); if (m <= 0) continue
                    val lit = (.55f - .55f * s).coerceIn(0f, 1f); val k = (d / .36f).coerceIn(0f, 1f).pow(.75f); val gain = .72f + .5f * lit; val rim = min(1f, exp(-max(d, 0f) * 26) * (.25f + .6f * lit) * .55f)
                    for (q in 0..2) { val sh = 16 - 8 * q; val hi = (l.hi shr sh and 255) / 255f; val lo = (l.lo shr sh and 255) / 255f; var v = min(1f, (hi + (lo - hi) * k) * gain); v += (1 - v) * rim; c[q] += (v - c[q]) * m }
                }
                grain = grain * 1103515245 + 12345; val g = ((grain ushr 16 and 255) / 255f - .5f) // hạt rất nhỏ: chuyển màu không thành vệt
                var out = 0xFF
                for (q in 0..2) out = out shl 8 or (c[q] * 255 + g * (if (q == 1) 4 else 8) + .5f).toInt().coerceIn(0, 255)
                px[i] = out
            }
            bitmap.setPixels(px, 0, w, 0, j, w, 1)
        }
        return bitmap
    }
}

/** Cảnh nằm sau kính: một bản rõ và một bản mờ, toạ độ theo khung chứa. */
class Scene(private val box: View) {
    var sharp: Bitmap? = null; private set
    var soft: Bitmap? = null; private set
    var turn = 0; private set
    private val panes = ArrayList<Glass>()
    fun add(g: Glass) { panes.add(g) }
    fun drop(g: Glass) { panes.remove(g) }
    fun release() {
        sharp = null
        soft = null
        turn++
        panes.forEach { it.release() }
    }
    fun set(clear: Bitmap, blur: Bitmap) { sharp = clear; soft = blur; turn++; for (g in panes.toTypedArray()) g.invalidateSelf() }
    fun shader(b: Bitmap, dx: Float, dy: Float, s: Float = 1f) = BitmapShader(b, Shader.TileMode.MIRROR, Shader.TileMode.MIRROR).apply {
        if (Build.VERSION.SDK_INT >= 33) filterMode = BitmapShader.FILTER_MODE_LINEAR
        position(this, b, Matrix(), dx, dy, s)
    }
    internal fun position(shader: BitmapShader, b: Bitmap, m: Matrix, dx: Float, dy: Float, s: Float) {
        m.setScale(box.width.toFloat() / b.width, box.height.toFloat() / b.height)
        m.postTranslate(-dx, -dy)
        if (s != 1f) m.postScale(1 / s, 1 / s)
        shader.setLocalMatrix(m)
    }
    companion object {
        /** Thu nhỏ rồi làm mờ ba lượt hộp: gần bằng Gauss, vài mili giây. */
        fun blur(src: Bitmap): Bitmap {
            val w = 192; val h = (src.height * w / src.width).coerceIn(1, 384)
            val small = Bitmap.createScaledBitmap(src, w, h, true)
            var a = IntArray(w * h); var b = IntArray(w * h); small.getPixels(a, 0, w, 0, 0, w, h)
            fun pass(from: IntArray, to: IntArray, w: Int, h: Int, r: Int) { // mờ ngang rồi xoay trục
                val n = 2 * r + 1
                for (y in 0 until h) { var cr = 0; var cg = 0; var cb = 0
                    for (k in -r..r) { val p = from[y * w + k.coerceIn(0, w - 1)]; cr += p shr 16 and 255; cg += p shr 8 and 255; cb += p and 255 }
                    for (x in 0 until w) { to[x * h + y] = 0xFF shl 24 or (cr / n shl 16) or (cg / n shl 8) or (cb / n)
                        val o = from[y * w + max(x - r, 0)]; val i = from[y * w + min(x + r + 1, w - 1)]; cr += (i shr 16 and 255) - (o shr 16 and 255); cg += (i shr 8 and 255) - (o shr 8 and 255); cb += (i and 255) - (o and 255) }
                }
            }
            repeat(3) { pass(a, b, w, h, 3); pass(b, a, h, w, 3) }
            return Bitmap.createBitmap(a, w, h, Bitmap.Config.ARGB_8888)
        }
    }
}

/**
 * Tấm kính: ảnh phía sau được làm mờ ở giữa và bẻ cong như thấu kính ở viền, viền bắt sáng theo hướng đèn.
 * Vẽ bằng một lượt AGSL; máy dưới Android 13 dùng bản mờ và viền sáng thường.
 */
class Glass(private val scene: Scene, private val v: View, var r: Float, private val tint: Int, private val clear: Float = 0f, private val bend: Float = 1f) : Drawable(), View.OnAttachStateChangeListener, ViewTreeObserver.OnPreDrawListener {
    private val p = Paint(Paint.ANTI_ALIAS_FLAG); private val d = v.resources.displayMetrics.density
    private var lens: RuntimeShader? = null
    private var fallback = false
    private val matrix = Matrix()
    private var source: Bitmap? = null
    private var softInput: BitmapShader? = null
    private var sharpInput: BitmapShader? = null
    private var rim: LinearGradient? = null
    private var rimWidth = 0f
    private var rimHeight = 0f
    private val at = IntArray(2); private var x = 0f; private var y = 0f; private var turn = -1; private var glow = 0f
    private val shape = RectF()
    private var lead = 0f; private var tail = 0f
    /** Thu kính vào trong khung của view: Dock chừa sẵn chỗ hai đầu để kính giãn ra khi biểu tượng phồng. */
    fun inset(a: Float, b: Float) { if (a != lead || b != tail) { lead = a; tail = b; v.invalidateOutline(); invalidateSelf() } }
    private var geometryChanged = false
    private var tall = 0f; private var zoom = 1f
    /** Tấm đang bung hay thu: chỉ phần này của view được thấy, và cả view đang phóng z lần. */
    fun frame(a: Float, b: Float, h: Float, round: Float, z: Float) { lead = a; tail = b; tall = h; r = round; zoom = z; geometryChanged = true; v.invalidateOutline(); invalidateSelf() }
    init { v.addOnAttachStateChangeListener(this); if (v.isAttachedToWindow) onViewAttachedToWindow(v) }
    /** Sáng lên khi chạm, 0 tới 1. */
    var press: Float get() = glow; set(k) { glow = k; invalidateSelf() }

    override fun onViewAttachedToWindow(x: View) { scene.add(this); v.viewTreeObserver.addOnPreDrawListener(this) }
    override fun onViewDetachedFromWindow(x: View) { scene.drop(this); release(); v.viewTreeObserver.removeOnPreDrawListener(this) }
    override fun onPreDraw(): Boolean { if (!v.isShown || !v.isHardwareAccelerated) return true; v.getLocationInWindow(at); if (at[0] + lead * zoom != x || at[1].toFloat() != y) invalidateSelf(); return true } // tấm đang trượt: khúc xạ phải trượt theo

    override fun draw(c: Canvas) {
        val w = bounds.width() - lead - tail; val h = if (tall > 0) min(tall, bounds.height().toFloat()) else bounds.height().toFloat(); val soft = scene.soft; val sharp = scene.sharp
        v.getLocationInWindow(at); val moved = at[0] + lead * zoom != x || at[1].toFloat() != y; x = at[0] + lead * zoom; y = at[1].toFloat()
        if (w <= 0f || h <= 0f || zoom <= 0f) return
        val round = min(r, min(w, h) / 2); val keep = c.save(); c.translate(lead, 0f); pane(c, w, h, round, soft, sharp, moved); c.restoreToCount(keep)
    }
    fun release() {
        p.shader = null
        lens = null
        source = null
        softInput = null
        sharpInput = null
        turn = -1
        invalidateSelf()
    }

    private fun pane(c: Canvas, w: Float, h: Float, round: Float, soft: Bitmap?, sharp: Bitmap?, moved: Boolean) {
        if (soft == null || sharp == null) {
            p.shader = null
            p.color = com.vigil.engine.ui.theme.Ui.colors(v.context).window
            c.drawRoundRect(0f, 0f, w, h, round, round, p)
            return
        }
        if (turn != scene.turn || moved || geometryChanged || source !== soft) {
            geometryChanged = false
            if (turn != scene.turn || source !== soft) {
                source = soft
                softInput = scene.shader(soft, x, y, zoom)
                sharpInput = scene.shader(sharp, x, y, zoom)
            } else {
                scene.position(softInput!!, soft, matrix, x, y, zoom)
                scene.position(sharpInput!!, sharp, matrix, x, y, zoom)
            }
            turn = scene.turn
        }
        p.color = -1
        // Ảnh chụp bằng CPU luôn dùng ảnh mờ, kể cả sau một khung GPU.
        if (!fallback && c.isHardwareAccelerated && Build.VERSION.SDK_INT >= 33) {
            try {
                val shader = lens ?: RuntimeShader(CODE).also { lens = it }
                shader.setInputShader("soft", softInput!!)
                shader.setInputShader("sharp", sharpInput!!)
                shader.setFloatUniform("size", w, h)
                shader.setFloatUniform("r", round)
                shader.setFloatUniform("d", d / zoom)
                shader.setFloatUniform("bend", bend)
                shader.setFloatUniform("clear", clear)
                shader.setFloatUniform("glow", glow)
                shader.setColorUniform("tint", tint)
                p.shader = shader
                c.drawRect(0f, 0f, w, h, p)
                p.shader = null
                return
            } catch (e: RuntimeException) {
                android.util.Log.w("Vigil", "AGSL", e)
                lens = null
                fallback = true
            }
        }
        p.shader = softInput
        shape.set(0f, 0f, w, h); p.style = Paint.Style.FILL; p.color = -1; c.drawRoundRect(shape, round, round, p); p.shader = null; p.color = tint; c.drawRoundRect(shape, round, round, p)
        if (rimWidth != w || rimHeight != h) {
            rimWidth = w
            rimHeight = h
            rim = LinearGradient(0f, 0f, w, h, intArrayOf(0x99FFFFFF.toInt(), 0x22FFFFFF, 0x66FFFFFF), null, Shader.TileMode.CLAMP)
        }
        shape.inset(d * .5f, d * .5f)
        p.style = Paint.Style.STROKE
        p.strokeWidth = d
        p.shader = rim
        c.drawRoundRect(shape, round, round, p)
        p.style = Paint.Style.FILL
        p.shader = null
    }
    override fun setAlpha(a: Int) { p.alpha = a }
    override fun setColorFilter(f: ColorFilter?) { p.colorFilter = f }
    @Deprecated("") override fun getOpacity() = PixelFormat.TRANSLUCENT

    companion object {
        /** Đặt kính làm nền của v, kèm bóng đổ đúng hình. */
        fun on(v: View, s: Scene, r: Float, tint: Int = 0x59101722, clear: Float = 0f, bend: Float = 1f, high: Float = 10f): Glass {
            val g = Glass(s, v, r, tint, clear, bend); v.background = g; val d = v.resources.displayMetrics.density; v.elevation = high * d
            v.outlineProvider = object : ViewOutlineProvider() {
                override fun getOutline(x: View, o: Outline) {
                    roundedOutline(o, g.lead.roundToInt(), x.width - g.tail.roundToInt(),
                        if (g.tall > 0) min(g.tall.roundToInt(), x.height) else x.height, g.r)
                    o.alpha = .75f
                }
            }
            v.clipToOutline = true
            return g
        }
        private const val CODE = """
            uniform shader soft; uniform shader sharp;
            uniform float2 size; uniform float r; uniform float d; uniform float bend; uniform float clear; uniform float glow;
            layout(color) uniform half4 tint;
            float edge(float2 q) { float2 k = abs(q) - (size * .5 - r); return length(max(k, float2(0.))) + min(max(k.x, k.y), 0.) - r; }
            half4 main(float2 p) {
                float2 q = p - size * .5; float e = edge(q);
                if (e > 0.) return half4(0);
                float2 k = abs(q) - (size * .5 - r); float2 n = k.x > 0. && k.y > 0. ? normalize(k) : (k.x > k.y ? float2(1, 0) : float2(0, 1)); n *= sign(q + .0001);
                float wide = min(16. * d, min(size.x, size.y) * .34);
                float t = clamp(1. + e / wide, 0., 1.);
                float push = (1. - sqrt(max(0., 1. - t * t))) * wide * 1.9 * bend;
                float2 a = p - n * push * 1.0; float2 b = p - n * push * 1.12; float2 c = p - n * push * .88;
                half3 s = half3(sharp.eval(b).r, sharp.eval(a).g, sharp.eval(c).b);
                half3 m = half3(soft.eval(b).r, soft.eval(a).g, soft.eval(c).b);
                half3 o = mix(m, s, half(clamp(clear + t * t * .55 * bend, 0., 1.)));
                half g = dot(o, half3(.3, .59, .11)); o = clamp(mix(half3(g), o, half(1.35)), half(0.), half(1.));
                o = mix(o, tint.rgb, tint.a);
                float l = dot(n, normalize(float2(-.55, -.83)));
                float rim = exp(e / (.9 * d)) * (.22 + .78 * pow(abs(l), 2.2));
                float body = pow(t, 5.) * (.10 + .16 * max(l, 0.));
                float top = max(0., 1. - p.y / size.y) * .05;
                o = o + (half3(1.) - o) * half(clamp(rim * .75 + body + top + glow * .14, 0., 1.));
                half v = half(clamp(-e, 0., 1.));
                return half4(o * v, v);
            }"""
    }
}

/** Biểu tượng bo góc nhiều màu cho các mục của Vigil, và khay sáng cho biểu tượng Windows không vuông. */
object Tile {
    enum class Kind { APPS, FILES, GEAR, WINDOWS, SHOP }
    fun shape(s: Float): Path { // bo góc liên tục: |x|^5 + |y|^5 = 1
        val q = Path(); val h = s / 2
        for (i in 0..96) { val a = Math.PI * 2 * i / 96; val c = cos(a); val n = sin(a); val x = h + h * Math.signum(c).toFloat() * Math.abs(c).pow(.42).toFloat(); val y = h + h * Math.signum(n).toFloat() * Math.abs(n).pow(.42).toFloat(); if (i == 0) q.moveTo(x, y) else q.lineTo(x, y) }
        q.close(); return q
    }
    private fun base(s: Int, a: Int, b: Int, act: (Canvas, Paint, Float) -> Unit): Bitmap {
        val o = Bitmap.createBitmap(s, s, Bitmap.Config.ARGB_8888); val c = Canvas(o); val p = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG); val f = s.toFloat(); val q = shape(f)
        p.shader = LinearGradient(0f, 0f, 0f, f, a, b, Shader.TileMode.CLAMP); c.drawPath(q, p); p.shader = null
        act(c, p, f / 100f)
        p.reset(); p.isAntiAlias = true; p.style = Paint.Style.STROKE; p.strokeWidth = f * .022f; p.shader = LinearGradient(0f, 0f, f * .4f, f, intArrayOf(0x8CFFFFFF.toInt(), 0x10FFFFFF, 0x38FFFFFF), null, Shader.TileMode.CLAMP); c.save(); c.clipPath(q); c.drawPath(q, p); c.restore()
        return o
    }
    fun own(k: Kind, s: Int): Bitmap = when (k) {
        Kind.APPS -> base(s, 0xFFF7F9FC.toInt(), 0xFFD5DCE6.toInt()) { c, p, u -> val col = intArrayOf(0xFF3F8DF2.toInt(), 0xFF2BC4B2.toInt(), 0xFFFF8A6B.toInt(), 0xFF8A6CF0.toInt(), 0xFFFFB84D.toInt(), 0xFF35C98A.toInt(), 0xFFF0637F.toInt(), 0xFF4BB4F0.toInt(), 0xFF6E7F95.toInt())
            for (i in 0..8) { p.color = col[i]; val x = (24 + i % 3 * 19) * u; val y = (24 + i / 3 * 19) * u; c.drawRoundRect(x, y, x + 14 * u, y + 14 * u, 4.5f * u, 4.5f * u, p) } }
        Kind.FILES -> base(s, 0xFF7CC8FF.toInt(), 0xFF1F74E8.toInt()) { c, p, u ->
            p.color = 0xFFDDF0FF.toInt(); val q = Path(); q.moveTo(20 * u, 36 * u); q.quadTo(20 * u, 29 * u, 27 * u, 29 * u); q.lineTo(41 * u, 29 * u); q.lineTo(48 * u, 36 * u); q.lineTo(73 * u, 36 * u); q.quadTo(80 * u, 36 * u, 80 * u, 43 * u); q.lineTo(80 * u, 60 * u); q.lineTo(20 * u, 60 * u); q.close(); c.drawPath(q, p)
            p.shader = LinearGradient(0f, 43 * u, 0f, 73 * u, -1, 0xFFC4E2FF.toInt(), Shader.TileMode.CLAMP); p.setShadowLayer(3 * u, 0f, -u, 0x330A3C80); c.drawRoundRect(20 * u, 43 * u, 80 * u, 73 * u, 7 * u, 7 * u, p); p.clearShadowLayer(); p.shader = null }
        Kind.SHOP -> base(s, 0xFF4FE0C6.toInt(), 0xFF0E8C7A.toInt()) { c, p, u -> // tay cầm
            p.color = -1; p.setShadowLayer(4 * u, 0f, u, 0x44003830); c.drawRoundRect(17 * u, 33 * u, 83 * u, 69 * u, 18 * u, 18 * u, p); p.clearShadowLayer(); p.color = 0xFF0E8C7A.toInt()
            c.drawRoundRect(28 * u, 48 * u, 46 * u, 54 * u, 2 * u, 2 * u, p); c.drawRoundRect(34 * u, 42 * u, 40 * u, 60 * u, 2 * u, 2 * u, p); c.drawCircle(70 * u, 45 * u, 4 * u, p); c.drawCircle(61 * u, 56 * u, 4 * u, p) }
        Kind.GEAR -> base(s, 0xFFB9C2CE.toInt(), 0xFF6B7685.toInt()) { c, p, u ->
            p.color = 0xFFF6F8FA.toInt(); c.save(); c.translate(50 * u, 50 * u); repeat(8) { c.drawRoundRect(-6 * u, -31 * u, 6 * u, -15 * u, 3 * u, 3 * u, p); c.rotate(45f) }; c.restore(); p.style = Paint.Style.STROKE; p.strokeWidth = 11 * u; c.drawCircle(50 * u, 50 * u, 17 * u, p); p.style = Paint.Style.FILL }
        Kind.WINDOWS -> base(s, 0xFF9B86FF.toInt(), 0xFF5A3FC0.toInt()) { c, p, u ->
            p.color = 0x80FFFFFF.toInt(); c.drawRoundRect(36 * u, 26 * u, 80 * u, 58 * u, 6 * u, 6 * u, p); p.color = -1; p.setShadowLayer(4 * u, 0f, u, 0x55201060); c.drawRoundRect(20 * u, 40 * u, 66 * u, 74 * u, 6 * u, 6 * u, p); p.clearShadowLayer(); p.color = 0xFFD9D1FF.toInt(); c.drawRoundRect(20 * u, 40 * u, 66 * u, 49 * u, 6 * u, 6 * u, p) }
    }
    /** Biểu tượng của EXE: hình kín bốn góc thì cắt bo, hình rời thì đặt trên khay sáng. */
    fun plate(i: Bitmap, s: Int): Bitmap {
        val soft = if (i.config == Bitmap.Config.HARDWARE) i.copy(Bitmap.Config.ARGB_8888, false) else i; val w = soft.width - 1; val h = soft.height - 1; val e = min(min(w, h), max(1, w / 24))
        val full = intArrayOf(soft.getPixel(e, e), soft.getPixel(w - e, e), soft.getPixel(e, h - e), soft.getPixel(w - e, h - e)).all { it ushr 24 > 200 }
        return base(s, 0xFFFBFCFD.toInt(), 0xFFD9E0E8.toInt()) { c, p, u ->
            val a = if (full) 0f else 15 * u; val z = max(soft.width, soft.height).toFloat(); val k = (s - 2 * a) / z; val bw = soft.width * k; val bh = soft.height * k
            if (full) { c.clipPath(shape(s.toFloat())); val cover = s / min(soft.width, soft.height).toFloat(); c.drawBitmap(soft, null, RectF((s - soft.width * cover) / 2, 0f, (s + soft.width * cover) / 2, soft.height * cover), p) }
            else c.drawBitmap(soft, null, RectF((s - bw) / 2, (s - bh) / 2, (s + bw) / 2, (s + bh) / 2), p)
        }
    }
    fun letter(name: String, s: Int): Bitmap {
        val hue = (name.lowercase().hashCode() and 0x7fffffff) % 6; val top = intArrayOf(0xFF5AA9FF.toInt(), 0xFF46D3BF.toInt(), 0xFFFF9E80.toInt(), 0xFFA08BFF.toInt(), 0xFFFFC163.toInt(), 0xFF6FD08C.toInt())[hue]; val low = intArrayOf(0xFF1F63D6.toInt(), 0xFF12897C.toInt(), 0xFFE0583F.toInt(), 0xFF5B3FC4.toInt(), 0xFFE58A1F.toInt(), 0xFF2B9150.toInt())[hue]
        // Bìa dọc cắt giữa ảnh. Viền của ô vuông sẽ lộ ở hai đầu.
        val bitmap = Bitmap.createBitmap(s, s, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bitmap)
        val side = s.toFloat()
        val paint = Paint(Paint.ANTI_ALIAS_FLAG)
        paint.shader = LinearGradient(0f, 0f, 0f, side, top, low, Shader.TileMode.CLAMP)
        canvas.drawRoundRect(0f, 0f, side, side, side * .1f, side * .1f, paint)
        paint.shader = null
        paint.color = -1
        paint.textAlign = Paint.Align.CENTER
        paint.typeface = android.graphics.Typeface.create("sans-serif-medium", 0)
        paint.textSize = side * .48f
        val initial = (name.firstOrNull { it.isLetterOrDigit() } ?: 'V').uppercaseChar().toString()
        canvas.drawText(initial, side / 2, (side - paint.ascent() - paint.descent()) / 2, paint)
        return bitmap
    }
}

/** Lò xo tắt dần tới hạn: đổi đích giữa chừng vẫn liền mạch, giữ vận tốc. */
class Spring(private val v: View, private val response: Float = .32f, private val damping: Float = 1f, private val set: (Float) -> Unit) : Runnable, View.OnAttachStateChangeListener {
    var now = 0f; private set
    private var speed = 0f; private var to = 0f; private var last = 0L; private var on = false; private var then: (() -> Unit)? = null
    override fun onViewAttachedToWindow(v: View) = Unit
    override fun onViewDetachedFromWindow(v: View) { halt() }
    fun jump(x: Float) { halt(); now = x; to = x; set(x) }
    fun go(x: Float, kick: Float = speed, end: (() -> Unit)? = null) {
        to = x; speed = kick; then = end
        if (!android.animation.ValueAnimator.areAnimatorsEnabled()) { jump(x); end?.invoke(); return }
        if (!on) {
            on = true
            last = System.nanoTime()
            v.addOnAttachStateChangeListener(this)
            v.postOnAnimation(this)
        }
    }
    fun halt(): Float {
        val s = speed
        if (on) v.removeOnAttachStateChangeListener(this)
        on = false
        then = null
        speed = 0f
        v.removeCallbacks(this)
        return s
    }
    override fun run() {
        if (!on) return
        val t = System.nanoTime(); var dt = min(.05f, (t - last) / 1e9f); last = t; val k = (2 * Math.PI / response).toFloat(); val span = max(1f, kotlin.math.abs(to))
        while (dt > 0) { val h = min(dt, .004f); speed += (-(now - to) * k * k - 2 * damping * k * speed) * h; now += speed * h; dt -= h }
        if (kotlin.math.abs(now - to) < span * .0015f && kotlin.math.abs(speed) < span * .02f) { val done = then; jump(to); done?.invoke() } else { set(now); v.postOnAnimation(this) }
    }
}

/** Dock: lướt ngón tay thì biểu tượng dưới ngón phồng lên, thả tay thì mở. */
class DockView(c: Context) : android.view.ViewGroup(c) {
    class Item(val view: View, val tap: () -> Unit, val hold: ((View) -> Unit)?, val gap: Boolean = false)
    private val d = resources.displayMetrics.density; private var items = listOf<Item>()
    private var cell = 0f; private val pad = 7 * d; private var finger = 0f; private var grown = 0f; private var live = false; private var held = false
    private val swell = Spring(this, .22f) { grown = it; place() }
    private val side = 46 * d; var glass: Glass? = null
    var named: ((View?, String) -> Unit)? = null; private var over: Item? = null
    init { clipChildren = false; clipToPadding = false; clipToOutline = false }
    override fun onDetachedFromWindow() {
        removeCallbacks(long)
        swell.halt()
        super.onDetachedFromWindow()
    }
    fun show(next: List<Item>) { removeCallbacks(long); swell.halt(); grown = 0f; live = false; over = null; removeAllViews(); items = next; for (i in next) addView(i.view); requestLayout() }
    override fun onMeasure(w: Int, h: Int) {
        val n = items.count { !it.gap }; val g = items.count { it.gap }; val room = MeasureSpec.getSize(w) - 2 * side - 2 * pad - g * 13 * d
        cell = min(52 * d, room / max(1, n)); val s = MeasureSpec.makeMeasureSpec((cell - 6 * d).roundToInt(), MeasureSpec.EXACTLY)
        for (i in items) i.view.measure(if (i.gap) MeasureSpec.makeMeasureSpec((d).roundToInt().coerceAtLeast(1), MeasureSpec.EXACTLY) else s, if (i.gap) MeasureSpec.makeMeasureSpec((cell * .62f).roundToInt(), MeasureSpec.EXACTLY) else s)
        setMeasuredDimension((n * cell + g * 13 * d + 2 * pad + 2 * side).roundToInt(), (cell + 2 * pad).roundToInt())
    }
    override fun onLayout(ch: Boolean, l: Int, t: Int, r: Int, b: Int) {
        var x = pad + side
        for (i in items) { val w = if (i.gap) 13 * d else cell; val a = (x + (w - i.view.measuredWidth) / 2).roundToInt(); val y = (height - i.view.measuredHeight) / 2; i.view.layout(a, y, a + i.view.measuredWidth, y + i.view.measuredHeight); i.view.pivotX = i.view.measuredWidth / 2f; i.view.pivotY = i.view.measuredHeight.toFloat(); x += w }
        place()
    }
    private fun place() { // phồng theo hình chuông quanh ngón tay, các ô bên dạt ra
        val wide = cell * 1.9f; val extra = FloatArray(items.size); var sum = 0f; var before = 0f
        for ((k, i) in items.withIndex()) { val x = i.view.left + i.view.width / 2f; val z = kotlin.math.abs(x - finger) / wide; val s = if (i.gap || z >= 1) 0f else grown * .55f * (.5f + .5f * cos(z * Math.PI).toFloat()); extra[k] = s * cell; sum += extra[k]; if (x < finger) before += extra[k] - if (kotlin.math.abs(x - finger) < cell / 2) extra[k] / 2 else 0f; if (!i.gap) { i.view.scaleX = 1 + s; i.view.scaleY = 1 + s } }
        var run = -before
        for ((k, i) in items.withIndex()) { i.view.translationX = run + extra[k] / 2; run += extra[k] }
        glass?.inset(max(0f, side - before), max(0f, side - (sum - before)))
    }
    private fun near(x: Float) = items.filter { !it.gap }.minByOrNull { kotlin.math.abs(it.view.left + it.view.width / 2f - x) }
    private val long = Runnable { over?.let { o -> o.hold?.let { held = true; o.view.performHapticFeedback(android.view.HapticFeedbackConstants.LONG_PRESS); end(); it(o.view) } } }
    private fun end() { live = false; removeCallbacks(long); named?.invoke(null, ""); swell.go(0f) }
    private var x0 = 0f
    override fun onInterceptTouchEvent(e: android.view.MotionEvent) = true
    @android.annotation.SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(e: android.view.MotionEvent): Boolean {
        when (e.actionMasked) {
            android.view.MotionEvent.ACTION_DOWN -> { if (e.x < side || e.x > width - side) return false; live = true; held = false; finger = e.x; x0 = e.x; over = near(e.x); swell.go(1f); over?.let { named?.invoke(it.view, it.view.contentDescription?.toString() ?: "") }; postDelayed(long, 450) }
            android.view.MotionEvent.ACTION_MOVE -> if (live) { finger = e.x; place(); if (kotlin.math.abs(e.x - x0) > 10 * d) removeCallbacks(long); val o = near(e.x); if (o !== over) { over = o; performHapticFeedback(android.view.HapticFeedbackConstants.CLOCK_TICK); o?.let { named?.invoke(it.view, it.view.contentDescription?.toString() ?: "") } } else o?.let { named?.invoke(it.view, it.view.contentDescription?.toString() ?: "") } }
            android.view.MotionEvent.ACTION_UP -> if (live) { val o = over; val ok = e.y > -cell * 1.3f; end(); if (ok && !held) o?.tap?.invoke() }
            android.view.MotionEvent.ACTION_CANCEL -> end()
        }
        return true
    }
}
