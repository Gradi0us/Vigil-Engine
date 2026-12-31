package com.vigil.engine

/** Main-thread ticket. A scan or installer may finish after Home lost focus or was recreated. */
internal class HomeLaunch {
    private var current: Any? = null
    private var sent = false

    fun begin(): Any? {
        if (current != null) return null
        sent = false
        return Any().also { current = it }
    }
    fun pending(ticket: Any) = current === ticket && !sent
    fun claim(ticket: Any): Boolean {
        if (!pending(ticket)) return false
        sent = true
        return true
    }
    fun clear(ticket: Any? = current) {
        if (ticket === current) current = null
    }

    enum class Route { FULL, WINDOW, RETURN_TO_DESK }
    companion object {
        // Private C drives cannot be mounted in the shared desktop. A saved
        // window preference remains intact if the user later restores slot 0.
        fun route(slot: Int, fullscreen: Boolean?, desktopIdle: Boolean): Route = when {
            slot == 0 && fullscreen == false -> Route.WINDOW
            !desktopIdle -> Route.RETURN_TO_DESK
            else -> Route.FULL
        }
        fun position(paths: List<String>, selected: String?) = paths.indexOf(selected).coerceAtLeast(0)
    }
}
