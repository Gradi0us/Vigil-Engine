package com.vigil.engine

import kotlin.math.abs

/** Window refresh preference only. No guest FPS limiter or synthesized frames.
 * Enter at THERMAL_STATUS_SEVERE, leave at LIGHT to avoid alternating modes on a noisy sample. */
internal class DisplayCadence {
    private var hot = false

    fun thermal(status: Int): Boolean {
        val next = when (status) {
            in 3..6 -> true
            in 0..1 -> false
            else -> hot
        }
        if (next == hot) return false
        hot = next
        return true
    }

    fun select(rates: List<Float>): Int {
        val valid = rates.indices.filter { rates[it].isFinite() && rates[it] > 0 }
        val fastest = valid.maxByOrNull { rates[it] } ?: return -1
        if (!hot || rates[fastest] <= 60f) return fastest
        // Don't force a 24/30 Hz video mode on phones without 60 Hz.
        return valid.filter { rates[it] >= 59f }.minByOrNull { abs(rates[it] - 60f) } ?: fastest
    }

    fun period(actual: Float?, requested: Float): Long {
        fun valid(hz: Float) = hz.isFinite() && hz in 5f..1000f
        val rate = actual?.takeIf(::valid) ?: requested.takeIf(::valid) ?: 60f
        return (1e9 / rate).toLong()
    }
}
