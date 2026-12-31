package com.vigil.engine.ui.kit

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.graphics.Shader
import com.vigil.engine.ui.glass.Contrast

/** Ảnh từ Covers đã giải mã trên CPU. Chỉ dựng bìa một lần trên luồng ảnh của kệ. */
internal object GameArt {
    data class Colors(val sky: Int, val base: Int)

    private val skies = intArrayOf(0x65adeb, 0xf19766, 0x69cfc7, 0xae97ee, 0xf0849b, 0x79c396, 0xffba69, 0x7e9bff)
    private val bases = intArrayOf(0x122b56, 0x572042, 0x123655, 0x2f2256, 0x432444, 0x123a40, 0x573034, 0x232561)
    private val iconSkies = intArrayOf(0x33dafe, 0xffad36, 0x1bdfba, 0xe078fc, 0xff7969, 0x81df44, 0xffc63a, 0x5bafff)
    private val iconBases = intArrayOf(0x0055d5, 0xe52b42, 0x007687, 0x6527e5, 0xd00c71, 0x007653, 0xd64413, 0x4933e4)

    private fun paletteIndex(title: String): Int {
        val hash = title.lowercase().hashCode()
        return (hash xor (hash ushr 16)) and 7
    }

    fun colors(title: String): Colors {
        val index = paletteIndex(title)
        return Colors(skies[index] or Color.BLACK, bases[index] or Color.BLACK)
    }

    fun iconColors(title: String): Colors {
        val index = paletteIndex(title)
        return Colors(iconSkies[index] or Color.BLACK, iconBases[index] or Color.BLACK)
    }

    fun initial(title: String): String {
        val text = title.trim().ifEmpty { "?" }
        return text.substring(0, Character.charCount(text.codePointAt(0))).uppercase()
    }

    // Kích thước trên khung 100 × 100. Giới hạn phóng 2× chỉ dùng cho bìa lớn.
    fun iconSpan(w: Int, h: Int, picture: Boolean): Float =
        if (isBadge(w, h) && !picture) 78f else 100f * maxOf(w, h) / minOf(w, h)

    fun colors(image: Bitmap): Colors {
        // Lấy mẫu thưa, bỏ vùng trong suốt quanh biểu tượng.
        var weight = 0
        var r = 0
        var g = 0
        var b = 0
        for (j in 0..7) for (i in 0..7) {
            val sample = image.getPixel((2 * i + 1) * image.width / 16, (2 * j + 1) * image.height / 16)
            val a = sample ushr 24
            r += (sample ushr 16 and 255) * a
            g += (sample ushr 8 and 255) * a
            b += (sample and 255) * a
            weight += a
        }
        val mean = if (weight == 0) 0x596480 else
            ((r / weight) shl 16) or ((g / weight) shl 8) or (b / weight)
        return Colors(Contrast.mix(mean, 0xeef3ff, 98) or Color.BLACK,
            Contrast.mix(mean, 0x0d172d, 192) or Color.BLACK)
    }

    // Ảnh nhỏ và biểu tượng gần vuông giữ trọn hình. Chỉ xén ảnh bìa lớn.
    fun isBadge(w: Int, h: Int) = minOf(w, h) < 96 || minOf(w, h) * 10 >= maxOf(w, h) * 9
    // Ảnh vuông đủ nét, kín cả bốn góc là tranh thật: phủ kín như bìa.
    fun isPicture(w: Int, h: Int, opaqueCorners: Boolean) = minOf(w, h) >= 96 && opaqueCorners
    fun isPicture(image: Bitmap): Boolean {
        val r = image.width - 1
        val b = image.height - 1
        return isPicture(image.width, image.height,
            listOf(0 to 0, r to 0, 0 to b, r to b).all { (x, y) -> image.getPixel(x, y) ushr 24 == 255 })
    }
    fun span(w: Int, h: Int, size: Int, fraction: Float): Float {
        val limit = size * fraction
        return if (minOf(w, h) < 96) minOf(limit, 2f * maxOf(w, h)) else limit
    }

    fun center(canvas: Canvas, image: Bitmap, span: Float, paint: Paint) {
        val k = span / (2 * maxOf(image.width, image.height))
        val x = k * image.width
        val y = k * image.height
        canvas.drawBitmap(image, null, RectF(50 - x, 50 - y, 50 + x, 50 + y), paint)
    }

    fun cover(title: String, image: Bitmap?, size: Int): Bitmap {
        if (image != null && (!isBadge(image.width, image.height) || isPicture(image))) return image
        val w = (size * 4 / 5).coerceAtLeast(1)
        val bitmap = Bitmap.createBitmap(w, size, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bitmap)
        canvas.scale(w / 100f, size / 125f)
        val p = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG or Paint.DITHER_FLAG)
        val colors = if (image == null) colors(title) else colors(image)
        p.shader = LinearGradient(12f, 4f, 42f, 108f, colors.sky, colors.base, Shader.TileMode.CLAMP)
        canvas.drawRect(0f, 0f, 100f, 125f, p)
        p.shader = null
        if (image == null) {
            val x = 33f + (title.hashCode() ushr 1) % 35
            p.color = 0x99fff4dc.toInt()
            canvas.drawCircle(x, 47f, 14f, p)
            p.style = Paint.Style.STROKE
            p.strokeWidth = .55f
            p.color = 0x55ffffff
            canvas.drawCircle(x, 47f, 19f, p)
            p.style = Paint.Style.FILL
        }
        val slope = Path()
        p.color = colors.base
        canvas.save()
        for (i in 0..2) {
            val y = 53f + i * 13
            slope.rewind()
            slope.moveTo(0f, y)
            slope.cubicTo(34f, y - 23, 60f, y + 29, 100f, y - 7)
            slope.lineTo(100f, 125f)
            slope.lineTo(0f, 125f)
            slope.close()
            p.alpha = 85 * (i + 1)
            canvas.drawPath(slope, p)
            canvas.scale(-1f, 1f, 50f, 0f)
        }
        canvas.restore()
        if (image != null) center(canvas, image, span(image.width, image.height, w, .52f) * 100 / w, p)
        return bitmap
    }
}
