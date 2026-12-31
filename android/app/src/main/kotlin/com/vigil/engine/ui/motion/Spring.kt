package com.vigil.engine.ui.motion

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.sin
import kotlin.math.sqrt

data class SpringSpec(val response: Float, val damping: Float)

object Springs {
    val WINDOW_OPEN = SpringSpec(.38f, .90f)
    val WINDOW_CLOSE = SpringSpec(.22f, 1f)
    val MINIMIZE = SpringSpec(.45f, 1f)
    val ZOOM = SpringSpec(.35f, 1f)
    val MOVE = SpringSpec(.40f, 1f)
    val SHEET = SpringSpec(.30f, 1f)
    val PAGE = SpringSpec(.28f, 1f)
    val KNOB = SpringSpec(.25f, .70f)
    val OVERVIEW = SpringSpec(.42f, .95f)
    val GAME = SpringSpec(.45f, 1f)
    val DOCK = SpringSpec(.22f, 1f)
}

/** Nghiệm giải tích theo giây, vận tốc tính theo đơn vị mỗi giây. */
internal class Spring(response: Float, private val damping: Float) {
    init { require(response > 0f && damping > 0f) }

    private val omega = 2 * PI / response
    private val decay = damping * omega
    private val frequency = sqrt(abs(omega * omega - decay * decay))
    private var x = 0.0
    private var v = 0.0
    private var goal = 0.0
    private var remaining = 0.0
    val value get() = x.toFloat()
    val velocity get() = v.toFloat()
    val running get() = remaining > 0

    fun snap(target: Float) {
        x = target.toDouble()
        goal = x
        v = 0.0
        remaining = 0.0
    }

    fun to(target: Float, velocity: Float = this.velocity) {
        goal = target.toDouble()
        v = velocity.toDouble()
        if (x == goal && damping >= 1f) v = 0.0
        remaining = if (x == goal && v == 0.0) 0.0 else 24 / decay
    }

    fun advance(seconds: Double) {
        if (!running || seconds <= 0) return
        remaining -= seconds
        val y = x - goal
        val c: Double
        val s: Double
        when {
            damping == 1f -> {
                c = exp(-decay * seconds)
                s = seconds * c
            }
            damping < 1f -> {
                val e = exp(-decay * seconds)
                c = e * cos(frequency * seconds)
                s = e * sin(frequency * seconds) / frequency
            }
            else -> {
                val a = exp((-decay + frequency) * seconds)
                val b = exp((-decay - frequency) * seconds)
                c = (a + b) / 2
                s = (a - b) / (2 * frequency)
            }
        }
        val next = c * y + s * (v + decay * y)
        v = c * v - s * (decay * v + omega * omega * y)
        x = goal + next
        // Khi đổi đích quá gần, giữ vận tốc đến lúc chạm đích rồi dừng.
        if (!running || (damping >= 1 && y != 0.0 && y * next <= 0) ||
            (abs(next) < .0005 && abs(v) < .005)) snap(goal.toFloat())
    }
}
