package com.vigil.engine.ui.motion

import kotlin.math.abs
import kotlin.math.exp

/** Một trục. Tọa độ ngón tay phải cùng hệ suốt lần kéo, thường là rawX hoặc rawY. */
class DragTracker {
    var value = 0f
        private set
    var velocity = 0f
        private set
    private var start = 0f
    private var sample = 0f
    private var time = 0L
    private var first = true

    fun down(pointer: Float, position: Float, timeMs: Long) {
        start = position - pointer
        value = position
        sample = value
        velocity = 0f
        time = timeMs
        first = true
    }

    fun move(pointer: Float, timeMs: Long, min: Float = -Float.MAX_VALUE,
             max: Float = Float.MAX_VALUE, resistance: Float = 0f): Float {
        val raw = pointer + start
        val edge = raw.coerceIn(min, max)
        val over = raw - edge
        value = if (resistance > 0) edge + over / (1 + abs(over) / resistance) else edge
        val dt = timeMs - time
        if (dt > 0) {
            val speed = (value - sample) * 1000 / dt
            val weight = if (first) 1f else 1f - exp(-dt / 35f)
            velocity = if (dt > 120) 0f else velocity + (speed - velocity) * weight
            time = timeMs
            sample = value
            first = false
        }
        return value
    }

    fun predicted(seconds: Float = .18f) = value + velocity * seconds
}
