package com.vigil.engine.ui.shell

import kotlin.math.abs

internal fun dockScale(distance: Float, zoom: Float): Float {
    val k = (1f - abs(distance) / 2.5f).coerceIn(0f, 1f)
    return 1f + zoom * k * k * (3f - 2f*k)
}

internal fun hideDock(revealed: Boolean, vigilFront: Boolean, overlap: Boolean, autoHide: Boolean) =
    !revealed && (vigilFront || overlap || autoHide)

internal fun Box.touches(left: Float, top: Float, right: Float, bottom: Float) =
    w > 0 && h > 0 && left < right && top < bottom &&
        left <= this.right && right >= x && top <= this.bottom && bottom >= y

/** Trượt qua rồi quay lại cũng không còn là một lần chạm. */
internal class DockTap(private val slop: Int) {
    private var x = 0f
    private var y = 0f
    private var valid = false
    fun down(x: Float, y: Float) {
        this.x = x
        this.y = y
        valid = true
    }
    fun cancel() { valid = false }
    fun track(x: Float, y: Float): Boolean {
        val dx = x - this.x
        val dy = y - this.y
        if (dx * dx + dy * dy > slop * slop) cancel()
        return valid
    }
}
