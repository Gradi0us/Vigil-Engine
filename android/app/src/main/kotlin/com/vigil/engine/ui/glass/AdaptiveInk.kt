package com.vigil.engine.ui.glass

import com.vigil.engine.ui.theme.Ui

/** Chọn lớp phủ mỏng nhất thỏa mọi mẫu dưới cùng một nhãn. */
internal class AdaptiveInk(val foreground: Int, val overlay: Int, private val limit: Double) {
    fun readable(color: Int) = Contrast.adjust(color, foreground) {
        val light = Contrast.luminance(it)
        (if (foreground == Ui.WHITE) light > limit else light < limit) &&
            Contrast.ratio(light, limit) >= 4.5
    }

    companion object {
        private fun strength(samples: IntArray, ink: Int, tint: Int, target: Double): Int {
            val light = Contrast.luminance(ink)
            fun passes(alpha: Int) = samples.all {
                Contrast.ratio(light, Contrast.luminance(Contrast.mix(it, tint, alpha))) >= target
            }
            if (passes(0)) return 0
            var low = 1
            var high = 255
            while (low < high) {
                val mid = (low + high) ushr 1
                if (passes(mid)) high = mid else low = mid + 1
            }
            return low
        }

        fun choose(samples: IntArray, minimum: Int = 0, target: Double = 4.6, fixed: Int? = null): AdaptiveInk {
            val darken = strength(samples, Ui.WHITE, Ui.BLACK, target)
            val lighten = strength(samples, Ui.BLACK, Ui.WHITE, target)
            val white = if (fixed != null) fixed == Ui.WHITE else darken < lighten || darken == lighten &&
                samples.sumOf(Contrast::luminance) < .179 * samples.size
            val ink = if (white) Ui.WHITE else Ui.BLACK
            val tint = if (white) Ui.BLACK else Ui.WHITE
            val alpha = maxOf(minimum, if (white) darken else lighten)
            var worst = if (white) 0.0 else 1.0
            for (sample in samples) {
                val l = Contrast.luminance(Contrast.mix(sample, tint, alpha))
                worst = if (white) maxOf(worst, l) else minOf(worst, l)
            }
            return AdaptiveInk(ink, (alpha shl 24) or (tint and 0xffffff), worst)
        }
    }
}
