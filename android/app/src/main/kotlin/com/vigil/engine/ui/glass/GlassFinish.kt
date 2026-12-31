package com.vigil.engine.ui.glass

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Rect
import android.graphics.RectF
import android.graphics.Shader
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Palette
import kotlin.math.ceil

/** Bóng ở cùng mặt phẳng với con. Hai vệt chéo thay ánh sáng theo pháp tuyến trên máy cũ. */
internal class GlassFinish(private val style: GlassStyle, palette: Palette, private val unit: Float) {
    private val cast = Paint(Paint.ANTI_ALIAS_FLAG)
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { this.style = Paint.Style.STROKE }
    private val wash = Paint()
    private val span = Dim.DOCK_CELL * unit
    private var dark = palette.scrim

    private var strip: Bitmap? = null
    private var stripHeight = 0f
    private var stripRadius = 0f
    private val from = Rect()
    private val to = RectF()
    private val smooth = Paint(Paint.FILTER_BITMAP_FLAG)

    init { update(palette) }

    fun update(palette: Palette) {
        dark = palette.scrim
        strip = null
        val depth = style.shadow * unit
        if (depth > 0f) {
            cast.color = android.graphics.Color.BLACK
            cast.setShadowLayer(depth, 0f, depth * .32f, dark)
        }
        if (style === GlassStyle.MENU_BAR) {
            val tint = palette.glass
            wash.shader = LinearGradient(0f, 0f, 0f, 1f,
                intArrayOf(tint, tint, tint and 0x00ffffff), floatArrayOf(0f, .6f, 1f), Shader.TileMode.CLAMP)
        }
        if (style.rim > 0f) {
            val light = palette.onAccent
            stroke.shader = LinearGradient(0f, 0f, span * 1.6f, span,
                light, light and 0x00ffffff, Shader.TileMode.CLAMP)
        }
    }

    // Dock co giãn bề ngang mỗi khung. Tính lại bóng mờ từng ấy lần rất tốn GPU,
    // nên dựng hai đầu một lần rồi kéo giãn phần giữa.
    private fun slices(canvas: Canvas, r: RectF, radius: Float): Boolean {
        val margin = ceil(style.shadow * unit * 2.5f)
        val end = margin + ceil(radius + margin)
        if (r.width() < 2 * (end - margin)) return false
        if (strip == null || stripHeight != r.height() || stripRadius != radius) {
            stripHeight = r.height()
            stripRadius = radius
            val image = Bitmap.createBitmap((end * 2 + 2).toInt(), ceil(r.height() + 2 * margin).toInt(), Bitmap.Config.ARGB_8888)
            Canvas(image).drawRoundRect(margin, margin, image.width - margin, margin + r.height(), radius, radius, cast)
            strip = image
        }
        val image = strip ?: return false
        val e = end.toInt()
        val left = r.left - margin
        val right = r.right + margin
        val top = r.top - margin
        val bottom = top + image.height
        fun part(a: Int, b: Int, x: Float, y: Float) {
            from.set(a, 0, b, image.height)
            to.set(x, top, y, bottom)
            canvas.drawBitmap(image, from, to, smooth)
        }
        part(0, e, left, left + end)
        part(e, e + 2, left + end, right - end)
        part(e + 2, image.width, right - end, right)
        return true
    }

    fun shadow(canvas: Canvas, shape: Path, r: RectF, radius: Float) {
        if (style.shadow <= 0f) return
        // Chỉ giữ phần mờ ngoài đường bao. Không để lớp màu đặc lót dưới mép kính.
        canvas.save()
        canvas.clipOutPath(shape)
        if (style !== GlassStyle.DOCK || !slices(canvas, r, radius)) canvas.drawPath(shape, cast)
        canvas.restore()
    }

    fun bar(canvas: Canvas, r: RectF, opacity: Int) {
        canvas.save()
        canvas.translate(r.left, r.top)
        canvas.scale(r.width(), r.height())
        wash.alpha = opacity
        canvas.drawRect(0f, 0f, 1f, 1f, wash)
        canvas.restore()
    }

    fun reflect(canvas: Canvas, r: RectF, radius: Float, press: Float) {
        if (style.rim <= 0f) return
        val w = r.width()
        val h = r.height()
        canvas.save()
        canvas.translate(r.left, r.top)
        val reach = minOf(Dim.LIGHT_GAP * unit, h * .25f)
        // Tịnh tiến đường viền lên trên để chỉ còn bóng sát đáy.
        wash.color = dark
        wash.style = Paint.Style.STROKE
        repeat(4) { i ->
            val shift = reach * (i + 1) / 8
            wash.strokeWidth = 2 * shift
            wash.alpha = 11
            canvas.drawRoundRect(0f, -shift, w, h - shift, radius, radius, wash)
        }
        glint(canvas, w, h, radius, reach, 1f + .2f * press)
        canvas.translate(w, h)
        canvas.scale(-1f, -1f)
        glint(canvas, w, h, radius, reach, .55f + .15f * press)
        canvas.restore()
    }

    private fun glint(canvas: Canvas, w: Float, h: Float, radius: Float, reach: Float, gain: Float) {
        for (i in 4 downTo 1) {
            stroke.strokeWidth = reach * i / 2
            stroke.alpha = (12 * gain).toInt()
            canvas.drawRoundRect(0f, 0f, w, h, radius, radius, stroke)
        }
        stroke.strokeWidth = maxOf(2f, unit * 1.5f)
        stroke.alpha = (198 * gain).toInt()
        canvas.drawRoundRect(0f, 0f, w, h, radius, radius, stroke)
    }
}
