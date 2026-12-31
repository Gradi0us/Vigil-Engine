package com.vigil.engine.ui.glass

import android.app.Activity
import android.content.ContextWrapper
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.view.FrameMetrics
import android.view.View
import android.view.Window
import java.util.WeakHashMap

enum class GlassTier {
    BITMAP, BLUR, LENS;

    companion object {
        fun current(hardware: Boolean): GlassTier = when {
            !hardware || Build.VERSION.SDK_INT < 31 -> BITMAP
            Build.VERSION.SDK_INT >= 33 -> if (FrameWatch.reduced) BLUR else LENS
            FrameWatch.reduced -> BITMAP
            else -> BLUR
        }
    }
}

internal class SlowFrames {
    private var consecutive = 0
    var reduced = false
        private set
    var slow = 0
        private set

    fun sample(duration: Long, budget: Long) {
        if (duration > budget) {
            slow++
            if (++consecutive >= 6) reduced = true
        } else consecutive = 0
    }

    fun pause() { consecutive = 0 }
}

/** Chia sẻ giữa các hiệu ứng đồng thời, chỉ hạ bậc một lần trong tiến trình. */
class FrameWatch private constructor() : Window.OnFrameMetricsAvailableListener {
    private var users = 0
    private var budget = 0L
    private var active: Window? = null
    var onChange: (() -> Unit)? = null

    fun begin(view: View) {
        if (!view.isAttachedToWindow || !view.isHardwareAccelerated) return
        val window = windowOf(view) ?: return
        if (users++ != 0) return
        budget = (1e9 / (view.display?.refreshRate ?: 60f).coerceAtLeast(1f)).toLong()
        active = window
        window.addOnFrameMetricsAvailableListener(this, handler)
    }

    fun end() {
        if (users == 0 || --users != 0) return
        active?.removeOnFrameMetricsAvailableListener(this)
        active = null
        frames.pause()
    }

    override fun onFrameMetricsAvailable(window: Window, metrics: FrameMetrics, dropped: Int) {
        if (window !== active || metrics.getMetric(FrameMetrics.FIRST_DRAW_FRAME) != 0L) return
        val previous = slowFrames
        val wasReduced = reduced
        frames.sample(metrics.getMetric(FrameMetrics.TOTAL_DURATION), budget)
        if (wasReduced != reduced) window.decorView.invalidate()
        if (slowFrames != previous) onChange?.invoke()
    }

    companion object {
        private val handler = Handler(Looper.getMainLooper())
        private val instances = WeakHashMap<Window, FrameWatch>()
        private val frames = SlowFrames()
        val slowFrames get() = frames.slow
        val reduced get() = frames.reduced

        private fun windowOf(view: View): Window? {
            var c = view.context
            while (c is ContextWrapper) {
                if (c is Activity) return c.window
                c = c.baseContext
            }
            return null
        }

        fun of(view: View): FrameWatch? = windowOf(view)?.let { instances.getOrPut(it) { FrameWatch() } }
    }
}
