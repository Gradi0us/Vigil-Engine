package com.vigil.engine

/** UI thread only. Android can replace the surface without pausing the activity. */
internal class PlayInputFocus(private val release: () -> Unit) {
    var active = false
        private set
    private var since = 0L

    fun update(resumed: Boolean, focused: Boolean, surfaceReady: Boolean, uptime: Long) {
        val next = resumed && focused && surfaceReady
        if (next == active) return
        active = next
        if (next) since = uptime else release()
    }

    // Repeats and subsequent fingers keep the original downTime, even after
    // focus returns. Joystick and hover events are independent samples.
    fun accepts(time: Long) = active && time >= since
}
