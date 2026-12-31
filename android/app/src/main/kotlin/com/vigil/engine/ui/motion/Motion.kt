package com.vigil.engine.ui.motion

import android.view.Choreographer
import android.view.View
import com.vigil.engine.ui.glass.FrameWatch
import com.vigil.engine.ui.theme.Ui

class Motion(private val view: View, response: Float, damping: Float, private val set: (Float) -> Unit) :
    Choreographer.FrameCallback, View.OnAttachStateChangeListener {
    constructor(view: View, spring: SpringSpec, set: (Float) -> Unit) :
        this(view, spring.response, spring.damping, set)

    private val spring = Spring(response, damping)
    private val clock = Choreographer.getInstance()
    private var watch: FrameWatch? = null
    private var finish: (() -> Unit)? = null
    private var last = 0L
    private var calm = false
    private var elapsed = 0.0
    private var originalAlpha = 1f
    private var destination = 0f
    private var switched = false
    private var initial = 0f
    internal var opacityOnly = false
    private var generation = 0
    val value get() = spring.value
    val velocity get() = spring.velocity
    var running = false
        private set

    fun to(target: Float, velocity: Float = this.velocity, end: (() -> Unit)? = null) {
        if (!view.isAttachedToWindow) {
            snap(target)
            end?.invoke()
            return
        }
        generation++
        finish = end
        destination = target
        initial = value
        spring.to(target, velocity)
        if (!spring.running) {
            complete()
            return
        }
        if (!running) {
            running = true
            calm = Ui.calm(view.context)
            originalAlpha = view.alpha
            view.addOnAttachStateChangeListener(this)
            watch = FrameWatch.of(view)
            watch?.begin(view)
            clock.postFrameCallback(this)
        }
        switched = false
        elapsed = 0.0
        last = System.nanoTime()
    }

    override fun doFrame(frameTimeNanos: Long) {
        if (!running) return
        val dt = (frameTimeNanos - last).coerceAtLeast(0L) * 1e-9
        last = frameTimeNanos
        val token = generation
        val done: Boolean
        if (calm && opacityOnly) {
            elapsed += dt
            val fraction = (elapsed / .15).toFloat().coerceAtMost(1f)
            spring.snap(initial + (destination - initial) * fraction)
            set(value)
            done = fraction >= 1f
        } else if (calm) {
            elapsed += dt
            val t = (elapsed / .15).toFloat().coerceAtMost(1f)
            if (!switched && t >= .5f) {
                switched = true
                view.alpha = originalAlpha
                spring.snap(destination)
                set(destination)
                originalAlpha = view.alpha
            }
            view.alpha = originalAlpha * kotlin.math.abs(2 * t - 1)
            done = t >= 1f
        } else {
            spring.advance(dt)
            done = !spring.running
            set(value)
        }
        if (!running) return
        if (done && generation == token) complete() else clock.postFrameCallback(this)
    }

    private fun complete() {
        val end = finish
        stop()
        end?.invoke()
    }

    fun stop(): Float {
        val speed = velocity
        generation++
        finish = null
        if (running) {
            running = false
            clock.removeFrameCallback(this)
            view.removeOnAttachStateChangeListener(this)
            watch?.end()
            watch = null
            if (calm && !opacityOnly) view.alpha = originalAlpha
        }
        spring.snap(value)
        return speed
    }

    fun snap(v: Float) {
        stop()
        spring.snap(v)
        set(v)
    }

    override fun onViewAttachedToWindow(v: View) = Unit
    override fun onViewDetachedFromWindow(v: View) { stop() }
}
