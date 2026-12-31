package com.vigil.engine.ui.shell

/** Mỗi lượt có vé riêng vì READY và lúc Android nhận trạng thái có thể đến muộn. */
internal class LeaveForGame {
    class Ticket internal constructor()
    enum class Event { READY, SAVED, STOPPED, FAILED, RETURNED }
    enum class Phase { UI, LEAVING, RETIRED }

    var phase = Phase.UI
        private set
    private var current: Ticket? = null
    var presented = false
        private set
    private var saved = false
    private var stopped = false

    fun begin(windows: Boolean): Ticket? {
        if (windows || phase != Phase.UI) return null
        phase = Phase.LEAVING
        presented = false
        saved = false
        stopped = false
        return Ticket().also { current = it }
    }

    fun pending(ticket: Ticket) = phase == Phase.LEAVING && current === ticket

    /** Chỉ trả true một lần. Kiểm lại cửa sổ ngay cả khi READY đã tới. */
    fun accept(ticket: Ticket, event: Event, windows: Boolean): Boolean {
        if (!pending(ticket)) return false
        if (windows || event == Event.RETURNED || event == Event.FAILED) {
            phase = Phase.UI
            current = null
            return false
        }
        when (event) {
            Event.READY -> presented = true
            Event.SAVED -> saved = true
            Event.STOPPED -> stopped = true
            else -> return false
        }
        if (!presented || !saved || !stopped) return false
        phase = Phase.RETIRED
        current = null
        return true
    }
}
