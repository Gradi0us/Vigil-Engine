package com.vigil.engine.ui.glass

import com.vigil.engine.ui.theme.Ui
import kotlin.math.pow

/** Ghép theo kênh sRGB trước khi đổi sang độ chói tuyến tính theo WCAG. */
object Contrast {
    private val linear = DoubleArray(256) {
        val c = it / 255.0
        if (c <= .04045) c / 12.92 else ((c + .055) / 1.055).pow(2.4)
    }

    fun luminance(color: Int) = .2126 * linear[color ushr 16 and 255] +
        .7152 * linear[color ushr 8 and 255] + .0722 * linear[color and 255]

    fun foreground(pixel: Int): Int {
        val l = luminance(pixel)
        return if (ratio(1.0, l) >= ratio(0.0, l)) Ui.WHITE
            else Ui.BLACK
    }

    fun ratio(first: Double, second: Double) = (maxOf(first, second) + .05) / (minOf(first, second) + .05)

    private fun channel(a: Int, b: Int, alpha: Int) =
        ((a and 255) * (255 - alpha) + (b and 255) * alpha + 127) / 255

    fun mix(base: Int, tint: Int, alpha: Int): Int =
        (channel(base ushr 16, tint ushr 16, alpha) shl 16) or
            (channel(base ushr 8, tint ushr 8, alpha) shl 8) or channel(base, tint, alpha)

    /** Cùng trọng số với ColorMatrix.setSaturation, kể cả khi một kênh bị cắt. */
    fun saturate(color: Int, gain: Float): Int {
        val r = color ushr 16 and 255
        val g = color ushr 8 and 255
        val b = color and 255
        val grey = (r * .213f + g * .715f + b * .072f) * (1 - gain) + .5f
        return ((grey + gain * r).toInt().coerceIn(0, 255) shl 16) or
            ((grey + gain * g).toInt().coerceIn(0, 255) shl 8) or
            (grey + gain * b).toInt().coerceIn(0, 255)
    }

    internal fun over(base: Int, overlay: Int) = mix(base, overlay, overlay ushr 24)

    /** Dịch màu nhấn về phía trắng hoặc đen vừa đủ, giữ sắc người dùng chọn. */
    internal fun adjust(color: Int, toward: Int, passes: (Int) -> Boolean): Int {
        for (step in 0..255 step 5) {
            val candidate = mix(color, toward, step) or (255 shl 24)
            if (passes(candidate)) return candidate
        }
        return toward
    }

    fun alpha(text: Int, tint: Int, requested: Int, samples: IntArray): Int {
        val foreground = luminance(text)
        var low = requested.coerceIn(0, 255)
        var high = 255
        if (samples.isEmpty()) return high
        while (low <= high) {
            val mid = (low + high) ushr 1
            var sum = 0.0
            for (color in samples) sum += luminance(mix(color, tint, mid))
            if (ratio(foreground, sum / samples.size) >= 4.5) {
                if (mid == requested) return mid
                high = mid - 1
            } else low = mid + 1
        }
        return low.coerceAtMost(255)
    }
}
