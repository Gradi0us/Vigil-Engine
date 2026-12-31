package com.vigil.engine

import kotlin.math.abs
import kotlin.math.roundToInt

/** One XInput slot. Android owns the physical state, the overlay only contributes to slot 0.
 * Called on the UI thread. No per-sample allocations or JNI call for an unchanged packet. */
internal class ControllerState(private val index: Int, private val send: Sink) {
    fun interface Sink {
        fun send(index: Int, on: Boolean, buttons: Int, lt: Int, rt: Int, lx: Int, ly: Int, rx: Int, ry: Int)
    }

    private class Packet {
        var on = false
        var bits = 0
        var lt = 0
        var rt = 0
        var lx = 0
        var ly = 0
        var rx = 0
        var ry = 0
        fun reset() {
            bits = 0; lt = 0; rt = 0; lx = 0; ly = 0; rx = 0; ry = 0
        }
    }

    private val pad = Packet()
    private val touch = Packet()
    private val sent = Packet()
    private var hat = 0
    private var digitalL = false
    private var digitalR = false

    private fun clearHardware() {
        pad.reset()
        hat = 0
        digitalL = false
        digitalR = false
    }

    fun connected(on: Boolean) {
        if (pad.on == on) return
        clearHardware()
        pad.on = on
        publish()
    }

    fun clear() {
        clearHardware()
        touch.reset()
        publish()
    }

    fun button(bit: Int, down: Boolean) {
        pad.bits = if (down) pad.bits or bit else pad.bits and bit.inv()
        publish()
    }

    // A button-only trigger must stay pressed while either stick moves.
    fun trigger(left: Boolean, down: Boolean) {
        if (left) digitalL = down else digitalR = down
        publish()
    }

    private fun stick(v: Float): Int {
        if (!v.isFinite() || abs(v) < .05f) return 0
        return (v.coerceIn(-1f, 1f) * 32767f).roundToInt()
    }

    private fun pressure(v: Float) = if (v.isFinite()) (v.coerceIn(0f, 1f) * 255f).roundToInt() else 0

    fun motion(x: Float, y: Float, z: Float, rz: Float, lt: Float, rt: Float, hx: Float, hy: Float) {
        pad.lx = stick(x); pad.ly = stick(-y)
        pad.rx = stick(z); pad.ry = stick(-rz)
        pad.lt = pressure(lt); pad.rt = pressure(rt)
        hat = (if (hy < -.5f) 1 else if (hy > .5f) 2 else 0) or
            (if (hx < -.5f) 4 else if (hx > .5f) 8 else 0)
        publish()
    }

    fun virtual(on: Boolean) {
        touch.reset()
        touch.on = on
        publish()
    }

    fun overlay(buttons: Int, lt: Int, rt: Int, lx: Int, ly: Int, rx: Int, ry: Int) {
        if (!touch.on) return
        touch.bits = buttons; touch.lt = lt; touch.rt = rt
        touch.lx = lx; touch.ly = ly; touch.rx = rx; touch.ry = ry
        publish()
    }

    private fun publish() {
        val on = pad.on || touch.on
        val bits = pad.bits or hat or touch.bits
        val lt = if (digitalL) 255 else maxOf(pad.lt, touch.lt)
        val rt = if (digitalR) 255 else maxOf(pad.rt, touch.rt)
        // A stick is one vector. Never combine X from the overlay with Y from the controller.
        val left = touch.lx != 0 || touch.ly != 0
        val right = touch.rx != 0 || touch.ry != 0
        val lx = if (left) touch.lx else pad.lx
        val ly = if (left) touch.ly else pad.ly
        val rx = if (right) touch.rx else pad.rx
        val ry = if (right) touch.ry else pad.ry
        if (sent.on == on && sent.bits == bits && sent.lt == lt && sent.rt == rt &&
            sent.lx == lx && sent.ly == ly && sent.rx == rx && sent.ry == ry) return
        sent.on = on; sent.bits = bits; sent.lt = lt; sent.rt = rt
        sent.lx = lx; sent.ly = ly; sent.rx = rx; sent.ry = ry
        send.send(index, on, bits, lt, rt, lx, ly, rx, ry)
    }
}

/** Relative camera motion mapped from display pixels to guest pixels.
 * Keep a signed fractional remainder for each axis, but measure tap distance in display pixels. */
internal class CameraDrag(private val send: (Int, Int) -> Unit) {
    private var px = 0f
    private var py = 0f
    private var carryX = 0f
    private var carryY = 0f
    private var moved = 0f
    private var since = 0L

    fun start(x: Float, y: Float, now: Long) {
        px = x; py = y; carryX = 0f; carryY = 0f; moved = 0f; since = now
    }

    fun motion(x: Float, y: Float, sx: Float, sy: Float) {
        if (!x.isFinite() || !y.isFinite() || !sx.isFinite() || !sy.isFinite()) return
        val dx = x - px; val dy = y - py
        px = x; py = y
        moved += abs(dx) + abs(dy)
        carryX += dx * sx; carryY += dy * sy
        val ix = carryX.roundToInt(); val iy = carryY.roundToInt()
        carryX -= ix; carryY -= iy
        if (ix != 0 || iy != 0) send(ix, iy)
    }

    fun isTap(now: Long) = moved < 24 && now - since in 0L until 250L
}
