package com.vigil.engine.ui.glass

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import kotlin.math.roundToInt

/** Ảnh nhỏ lưu theo nguồn, không chụp hay làm mờ lại khi chỉ kính di chuyển. */
internal class Preview(width: Int, height: Int) {
    private val scale = minOf(1f, 192f / maxOf(width, height))
    private val w = (width * scale).roundToInt().coerceAtLeast(1)
    private val h = (height * scale).roundToInt().coerceAtLeast(1)
    private val raw = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
    private val blurred = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
    private val pixels = IntArray(w * h)
    private val scratch = IntArray(w * h)
    private val bounds = RectF(0f, 0f, width.toFloat(), height.toFloat())
    private val paint = Paint(Paint.FILTER_BITMAP_FLAG)
    val canvas = Canvas(raw).apply { scale(w.toFloat() / width, h.toFloat() / height) }

    fun reset() { raw.eraseColor(0) }

    fun finish() {
        raw.getPixels(pixels, 0, w, 0, 0, w, h)
        repeat(2) {
            pass(pixels, scratch, h, w, w, 1)
            pass(scratch, pixels, w, h, 1, w)
        }
        blurred.setPixels(pixels, 0, w, 0, 0, w, h)
    }

    // Cửa sổ trượt, lặp điểm biên để không lẫn màu ngoài ảnh.
    private fun pass(input: IntArray, output: IntArray, rows: Int, size: Int, rowStep: Int, step: Int) {
        val radius = 4
        val n = radius * 2 + 1
        for (row in 0 until rows) {
            val base = row * rowStep
            var a = 0
            var r = 0
            var g = 0
            var b = 0
            for (i in -radius until size + radius) {
                val plus = input[base + i.coerceIn(0, size - 1) * step]
                a += plus ushr 24
                r += plus ushr 16 and 255
                g += plus ushr 8 and 255
                b += plus and 255
                if (i < radius) continue
                output[base + (i - radius) * step] = (a / n shl 24) or
                    (r / n shl 16) or (g / n shl 8) or (b / n)
                val minus = input[base + (i - 2 * radius).coerceAtLeast(0) * step]
                a -= minus ushr 24
                r -= minus ushr 16 and 255
                g -= minus ushr 8 and 255
                b -= minus and 255
            }
        }
    }

    fun draw(canvas: Canvas) { canvas.drawBitmap(blurred, null, bounds, paint) }
}
