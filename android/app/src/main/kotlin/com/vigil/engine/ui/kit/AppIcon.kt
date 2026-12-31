package com.vigil.engine.ui.kit

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.graphics.Shader

/** Dựng trước ở cỡ đích (px), giữ bitmap ở nơi sử dụng. */
object AppIcon {
    enum class Kind(val light: Int, val deep: Int) {
        APPS(0xfffdfdff.toInt(), 0xffbbcde4.toInt()),
        FILES(0xff77ddff.toInt(), 0xff1961d6.toInt()),
        LIBRARY(0xff67ebbf.toInt(), 0xff007063.toInt()),
        SETTINGS(0xffccd9ea.toInt(), 0xff485569.toInt()),
        TRASH(0xfff7fafc.toInt(), 0xffacc0db.toInt()),
        WINDOWS(0xffbaaaff.toInt(), 0xff5537bc.toInt())
    }

    private fun tile(size: Int, kind: Kind, dark: Boolean, draw: Canvas.(Paint) -> Unit): Bitmap {
        val bitmap = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bitmap)
        canvas.scale(size / 100f, size / 100f)
        val shape = Path().apply {
            moveTo(50f, 0f)
            cubicTo(94f, 0f, 100f, 6f, 100f, 50f)
            cubicTo(100f, 94f, 94f, 100f, 50f, 100f)
            cubicTo(6f, 100f, 0f, 94f, 0f, 50f)
            cubicTo(0f, 6f, 6f, 0f, 50f, 0f)
            close()
        }
        val p = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
        canvas.save()
        canvas.clipPath(shape)
        p.tone(if (dark) 0xff394152.toInt() else kind.light, if (dark) 0xff0b101d.toInt() else kind.deep)
        canvas.drawPath(shape, p)
        p.shader = null
        draw.invoke(canvas, p)
        canvas.restore()
        p.clearShadowLayer()
        p.style = Paint.Style.STROKE
        p.strokeWidth = 1.5f
        p.tone(0x99ffffff.toInt(), 0x27051128)
        canvas.scale(.982f, .982f, 50f, 50f)
        canvas.drawPath(shape, p)
        return bitmap
    }

    private fun Paint.tone(a: Int, b: Int) {
        color = -1
        shader = LinearGradient(35f, 6f, 53f, 91f, a, b, Shader.TileMode.CLAMP)
    }

    fun own(kind: Kind, size: Int, dark: Boolean = false) = tile(size, kind, dark) { p ->
        val ice = if (dark) kind.light else -1
        val shade = if (dark) kind.deep else 0xffc2d8fa.toInt()
        p.setShadowLayer(4f, 0f, 3f, 0x49031538)
        when (kind) {
            Kind.APPS -> {
                val colors = intArrayOf(0x299bff, 0xff985c, 0x7166ee, 0x29c895, 0xf55982, 0x209ed7, 0x885ae9, 0xfaa424, 0x2cc2cc)
                for (i in colors.indices) {
                    val x = 19f + i % 3 * 22
                    val y = 19f + i / 3 * 22
                    p.color = colors[i] or (255 shl 24)
                    drawRoundRect(x, y, x + 18, y + 18, 6f, 6f, p)
                }
            }
            Kind.FILES -> {
                p.color = ice
                val tab = Path().apply {
                    moveTo(15f, 65f); lineTo(15f, 31f); quadTo(15f, 24f, 23f, 24f)
                    lineTo(40f, 24f); lineTo(48f, 32f); lineTo(78f, 32f)
                    quadTo(85f, 32f, 85f, 40f); lineTo(85f, 65f); close()
                }
                drawPath(tab, p)
                p.color = 0xff689ae9.toInt()
                drawRoundRect(20f, 38f, 80f, 71f, 6f, 6f, p)
                p.tone(ice, shade)
                drawRoundRect(13f, 44f, 87f, 77f, 8f, 8f, p)
            }
            Kind.LIBRARY -> {
                p.tone(ice, if (dark) shade else 0xffddfff4.toInt())
                drawRoundRect(14f, 30f, 86f, 70f, 20f, 20f, p)
                p.shader = null
                p.clearShadowLayer()
                p.color = 0xff065051.toInt()
                drawRoundRect(24f, 47f, 44f, 53f, 3f, 3f, p)
                drawRoundRect(31f, 40f, 37f, 60f, 3f, 3f, p)
                drawCircle(62f, 55f, 4.5f, p)
                drawCircle(72f, 45f, 4.5f, p)
            }
            Kind.SETTINGS -> {
                p.color = 0xff293344.toInt()
                drawCircle(50f, 50f, 37f, p)
                p.tone(ice, shade)
                save()
                repeat(12) {
                    drawRoundRect(46f, 16f, 54f, 32f, 3f, 3f, p)
                    rotate(30f, 50f, 50f)
                }
                restore()
                drawCircle(50f, 50f, 26f, p)
                p.tone(0xff1b2030.toInt(), 0xff8392ae.toInt())
                drawCircle(50f, 50f, 17f, p)
                p.tone(ice, shade)
                drawCircle(50f, 50f, 9f, p)
            }
            Kind.WINDOWS -> {
                p.tone(0xffdfceff.toInt(), 0xff8b66ef.toInt())
                drawRoundRect(35f, 22f, 84f, 61f, 8f, 8f, p)
                p.tone(ice, shade)
                drawRoundRect(16f, 39f, 69f, 78f, 8f, 8f, p)
                p.clearShadowLayer()
                p.shader = null
                p.color = 0xff6251b8.toInt()
                repeat(3) { drawCircle(24f + it * 6, 46f, 1.8f, p) }
            }
            Kind.TRASH -> {
                p.tone(-1, 0xff738bae.toInt())
                drawRoundRect(28f, 33f, 72f, 80f, 9f, 9f, p)
                p.shader = null
                p.color = 0xff526682.toInt()
                repeat(3) { drawRoundRect(38f + it * 10, 43f, 42f + it * 10, 71f, 2f, 2f, p) }
                p.tone(-1, shade)
                drawRoundRect(41f, 19f, 59f, 30f, 5f, 5f, p)
                drawRoundRect(23f, 26f, 77f, 34f, 4f, 4f, p)
            }
        }
    }

    fun plate(icon: Bitmap, size: Int, dark: Boolean = false) = tile(size, Kind.APPS, dark) { p ->
        val src = if (icon.config == Bitmap.Config.HARDWARE) icon.copy(Bitmap.Config.ARGB_8888, false) else icon
        val k = 38f / maxOf(src.width, src.height)
        val x = src.width * k
        val y = src.height * k
        drawBitmap(src, null, RectF(50 - x, 50 - y, 50 + x, 50 + y), p)
    }
}
