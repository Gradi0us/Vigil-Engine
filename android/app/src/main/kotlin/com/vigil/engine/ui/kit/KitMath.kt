package com.vigil.engine.ui.kit

import kotlin.math.roundToInt

internal fun fraction(x: Float) = if (x.isNaN()) 0f else x.coerceIn(0f, 1f)
internal fun quantize(x: Float, steps: Int): Float {
    val v = fraction(x)
    return if (steps <= 0) v else (v * steps).roundToInt().toFloat() / steps
}

internal fun dragPosition(x: Float, origin: Float, start: Float, travel: Float) =
    if (travel > 0f) fraction(start + (x - origin) / travel) else start

internal fun menuLeft(anchor: Int, width: Int, limit: Int, parentWidth: Int = 0): Int {
    val right = anchor + parentWidth
    val x = if (parentWidth > 0 && right + width > limit) anchor - width else right
    return x.coerceIn(0, (limit - width).coerceAtLeast(0))
}

internal fun menuTop(top: Int, bottom: Int, height: Int, limit: Int, center: Int = -1): Int {
    val y = when {
        center >= 0 -> (top + bottom) / 2 - center
        bottom + height <= limit || limit - bottom >= top -> bottom
        else -> top - height
    }
    return y.coerceIn(0, (limit - height).coerceAtLeast(0))
}

/** Cắt bớt phần cuộn thay vì đẩy mục được chọn ra khỏi tâm nút. */
internal fun menuHeight(mid: Int, center: Int, content: Int, limit: Int): Int {
    val before = minOf(mid, center)
    val after = minOf(limit - mid, content - center)
    return (before + after).coerceIn(0, limit)
}

internal fun nextChoice(from: Int, direction: Int, allowed: BooleanArray): Int {
    var i = from
    repeat(allowed.size) {
        i = (i + direction + allowed.size) % allowed.size
        if (allowed[i]) return i
    }
    return -1
}
