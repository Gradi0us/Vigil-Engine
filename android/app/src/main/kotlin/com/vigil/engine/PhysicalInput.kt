package com.vigil.engine

/** UI thread only. Android already normalises USB HID and Bluetooth HID. */
internal class PhysicalInput(
    private val sendKey: (Int, Boolean) -> Boolean,
    private val sendButton: (Int, Boolean) -> Unit,
    private val move: (Int, Int) -> Unit,
    private val scroll: (Int) -> Unit
) {
    private class Device {
        val keys = mutableSetOf<Int>()
        var buttons = 0
        var x = 0f
        var y = 0f
        var wheel = 0f
    }
    private val devices = mutableMapOf<Int, Device>()
    private fun device(id: Int) = devices.getOrPut(id) { Device() }

    fun key(id: Int, code: Int, down: Boolean): Boolean {
        val d = device(id)
        if (down) {
            if (code in d.keys) return sendKey(code, true) // hardware auto-repeat
            if (devices.values.none { code in it.keys } && !sendKey(code, true)) return false
            d.keys.add(code)
        } else {
            if (!d.keys.remove(code)) return false
            if (devices.values.none { code in it.keys }) sendKey(code, false)
        }
        return true
    }

    // Android BUTTON_PRIMARY through BUTTON_FORWARD use consecutive bits 0..4.
    fun buttons(id: Int, state: Int) {
        val d = device(id)
        val next = state and 31
        val changed = next xor d.buttons
        if (changed == 0) return
        d.buttons = next
        for (i in 0..4) {
            val bit = 1 shl i
            if (changed and bit != 0 && devices.values.none { it !== d && it.buttons and bit != 0 })
                sendButton(i, next and bit != 0)
        }
    }

    fun relative(id: Int, dx: Float, dy: Float) {
        if (!dx.isFinite() || !dy.isFinite()) return
        val d = device(id)
        d.x += dx
        d.y += dy
        val x = d.x.toInt()
        val y = d.y.toInt()
        d.x -= x
        d.y -= y
        if (x != 0 || y != 0) move(x, y)
    }

    fun wheel(id: Int, detents: Float) {
        if (!detents.isFinite()) return
        val d = device(id)
        d.wheel += detents * 120f
        val delta = d.wheel.toInt()
        d.wheel -= delta
        if (delta != 0) scroll(delta)
    }

    fun resetPointer() {
        for ((id, d) in devices) {
            buttons(id, 0)
            d.x = 0f
            d.y = 0f
            d.wheel = 0f
        }
    }

    fun disconnect(id: Int) {
        val d = devices[id] ?: return
        buttons(id, 0)
        devices.remove(id)
        for (code in d.keys) if (devices.values.none { code in it.keys }) sendKey(code, false)
    }

    fun releaseAll() {
        while (devices.isNotEmpty()) disconnect(devices.keys.first())
    }
}
