package com.vigil.engine.ui.motion

/** Cùng tiến độ luôn cho cùng lưới, kể cả khi kéo ngược. */
internal class GenieMesh {
    val vertices = FloatArray((ROWS + 1) * (COLS + 1) * 2)

    private fun ease(value: Float): Float {
        val x = value.coerceIn(0f, 1f)
        return x * x * (3 - 2 * x)
    }

    fun update(progress: Float, left: Float, top: Float, width: Float, height: Float,
               dockX: Float, dockY: Float, dockWidth: Float, dockHeight: Float, flat: Boolean = false) {
        var index = 0
        for (row in 0..ROWS) {
            val f = row.toFloat() / ROWS
            val near = if (dockY >= top) f else 1 - f
            val local = (progress - .32f * (1 - near)) / .68f
            val pinch = if (flat) progress else ease(local * 1.6f)
            val travel = if (flat) progress else ease(local)
            val x = left + (dockX - left) * pinch
            val w = width + (dockWidth - width) * pinch
            val y = top + f * height
            val dest = dockY + f * dockHeight
            for (column in 0..COLS) {
                vertices[index++] = x + w * column / COLS
                vertices[index++] = y + (dest - y) * travel
            }
        }
    }

    companion object {
        const val ROWS = 48
        const val COLS = 16
    }
}
