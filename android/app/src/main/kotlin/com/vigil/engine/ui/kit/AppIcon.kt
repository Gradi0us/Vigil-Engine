package com.vigil.engine.ui.kit

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface

/** Dựng ở cỡ đích, không tạo hình hay đổ bóng lại khi Dock phóng to. */
object AppIcon {
    enum class Kind(val light: Int, val deep: Int) {
        APPS(0xffbd72e5.toInt(), 0xff8131bc.toInt()),
        FILES(0xff58acff.toInt(), 0xff0968e6.toInt()),
        LIBRARY(0xfff671a6.toInt(), 0xffcc2869.toInt()),
        SETTINGS(0xffa8adb6.toInt(), 0xff555b66.toInt()),
        TRASH(0xffa9aeb9.toInt(), 0xff616774.toInt()),
        WINDOWS(0xff50bdad.toInt(), 0xff087d70.toInt())
    }

    private fun tile(size: Int, top: Int, base: Int, dark: Boolean, draw: Canvas.(Paint) -> Unit): Bitmap {
        val bitmap = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bitmap)
        canvas.scale(size / 100f, size / 100f)
        val shape = Path().apply {
            moveTo(50f, 1f)
            lineTo(64f, 1f)
            cubicTo(90f, 1f, 99f, 10f, 99f, 36f)
            lineTo(99f, 64f)
            cubicTo(99f, 90f, 90f, 99f, 64f, 99f)
            lineTo(36f, 99f)
            cubicTo(10f, 99f, 1f, 90f, 1f, 64f)
            lineTo(1f, 36f)
            cubicTo(1f, 10f, 10f, 1f, 36f, 1f)
            close()
        }
        val p = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
        p.shader = LinearGradient(50f, 1f, 50f, 99f, top, base, Shader.TileMode.CLAMP)
        canvas.drawPath(shape, p)
        p.shader = null
        if (dark) {
            p.color = 0x20031229
            canvas.drawPath(shape, p)
        }
        canvas.save()
        canvas.clipPath(shape)
        p.color = Color.WHITE
        draw.invoke(canvas, p)
        canvas.restore()
        p.reset()
        p.isAntiAlias = true
        p.style = Paint.Style.STROKE
        p.strokeWidth = 1.4f
        p.color = Color.WHITE
        p.shader = LinearGradient(50f, 0f, 50f, 100f, 0x78ffffff, 0x28ffffff, Shader.TileMode.CLAMP)
        canvas.drawPath(shape, p)
        return bitmap
    }

    fun own(kind: Kind, size: Int, dark: Boolean = false) = tile(size, kind.light, kind.deep, dark) { p ->
        val mark = Path().apply {
            when (kind) {
                Kind.APPS -> for (x in 22..56 step 34) for (y in 22..56 step 34) {
                    addRoundRect(x.toFloat(), y.toFloat(), x+22f, y+22f, 2f, 2f, Path.Direction.CW)
                }
                Kind.FILES -> {
                    moveTo(18f, 68f)
                    lineTo(18f, 31f)
                    quadTo(18f, 25f, 24f, 25f)
                    lineTo(39f, 25f)
                    lineTo(49f, 35f)
                    lineTo(76f, 35f)
                    quadTo(82f, 35f, 82f, 41f)
                    lineTo(82f, 68f)
                    quadTo(82f, 74f, 76f, 74f)
                    lineTo(24f, 74f)
                    quadTo(18f, 74f, 18f, 68f)
                    close()
                    moveTo(18f, 45f)
                    lineTo(82f, 45f)
                }
                Kind.LIBRARY -> {
                    moveTo(36f, 29f)
                    lineTo(64f, 29f)
                    cubicTo(75f, 29f, 78f, 36f, 81f, 50f)
                    lineTo(84f, 65f)
                    cubicTo(86f, 76f, 78f, 79f, 71f, 72f)
                    lineTo(61f, 62f)
                    lineTo(39f, 62f)
                    lineTo(29f, 72f)
                    cubicTo(22f, 79f, 14f, 76f, 16f, 65f)
                    lineTo(19f, 50f)
                    cubicTo(22f, 36f, 25f, 29f, 36f, 29f)
                    close()
                    moveTo(29f, 46f); lineTo(43f, 46f)
                    moveTo(36f, 39f); lineTo(36f, 53f)
                    moveTo(60f, 50f); lineTo(60.2f, 50f)
                    moveTo(69f, 42f); lineTo(69.2f, 42f)
                }
                Kind.SETTINGS -> {
                    val angles = doubleArrayOf(-15.0, -8.0, 8.0, 15.0)
                    for (tooth in 0..7) {
                        val angle = tooth * 45 - 90
                        for (point in 0..3) {
                            val a = Math.toRadians(angle + angles[point])
                            val r = if (point == 1 || point == 2) 31f else 25f
                            val x = 50f + r * kotlin.math.cos(a).toFloat()
                            val y = 50f + r * kotlin.math.sin(a).toFloat()
                            if (tooth == 0 && point == 0) moveTo(x, y) else lineTo(x, y)
                        }
                    }
                    close()
                    addCircle(50f, 50f, 12f, Path.Direction.CW)
                }
                Kind.WINDOWS -> {
                    addRoundRect(20f, 25f, 47f, 55f, 2f, 2f, Path.Direction.CW)
                    addRoundRect(57f, 25f, 80f, 39f, 2f, 2f, Path.Direction.CW)
                    addRoundRect(20f, 65f, 47f, 76f, 2f, 2f, Path.Direction.CW)
                    addRoundRect(57f, 49f, 80f, 76f, 2f, 2f, Path.Direction.CW)
                }
                Kind.TRASH -> {
                    moveTo(22f, 31f); lineTo(78f, 31f)
                    moveTo(40f, 30f); lineTo(40f, 21f); lineTo(60f, 21f); lineTo(60f, 30f)
                    moveTo(29f, 32f); lineTo(33f, 78f); lineTo(67f, 78f); lineTo(71f, 32f)
                    moveTo(43f, 44f); lineTo(44f, 65f)
                    moveTo(57f, 44f); lineTo(56f, 65f)
                }
            }
        }
        p.style = Paint.Style.STROKE
        p.strokeCap = Paint.Cap.ROUND
        p.strokeJoin = Paint.Join.ROUND
        p.strokeWidth = 5.2f
        p.color = Color.WHITE
        p.setShadowLayer(2f, 0f, 1.5f, 0x38031229)
        drawPath(mark, p)
    }

    internal fun letter(title: String, size: Int, dark: Boolean, face: Typeface): Bitmap {
        val colors = GameArt.colors(title)
        return tile(size, colors.sky, colors.base, dark) { p ->
            p.color = Color.WHITE
            p.textAlign = Paint.Align.CENTER
            p.typeface = face
            p.textSize = 51f
            val text = title.trim().ifEmpty { "?" }
            val initial = text.substring(0, Character.charCount(text.codePointAt(0))).uppercase()
            p.textSize *= minOf(1f, 66f / p.measureText(initial))
            drawText(initial, 50f, 50f - (p.ascent() + p.descent()) / 2, p)
        }
    }

    fun plate(icon: Bitmap, size: Int, dark: Boolean = false): Bitmap {
        val src = if (icon.config == Bitmap.Config.HARDWARE) icon.copy(Bitmap.Config.ARGB_8888, false) else icon
        val colors = GameArt.colors(src)
        return tile(size, colors.sky, colors.base, dark) { p ->
            val span = if (GameArt.isBadge(src.width, src.height) && !GameArt.isPicture(src))
                GameArt.span(src.width, src.height, size, .74f) * 100f / size
            else 100f * maxOf(src.width, src.height) / minOf(src.width, src.height)
            GameArt.center(this, src, span, p)
        }
    }
}
