package com.vigil.engine.ui.shell

import com.vigil.engine.ui.motion.Spring
import com.vigil.engine.ui.motion.Springs
import kotlin.math.abs

/** Độ lệch so với bố cục cuối. Đổi hệ tọa độ khi layout, giữ vận tốc theo pixel/giây. */
internal class DockMotion {
    private val offset = Spring(Springs.DOCK.response, 1f)
    private val magnification = Spring(Springs.DOCK.response, 1f)
    private val presence = Spring(Springs.DOCK.response, 1f)
    private var placed = false
    var center = 0f
        private set
    var scale = 0f
        private set
    val velocity get() = offset.velocity
    // Dùng phần nghìn để ngưỡng dừng tuyệt đối của Spring không làm ô chốt sớm hơn hai mép.
    val amount get() = presence.value / 1000f
    val running get() = offset.running || magnification.running || presence.running

    fun place(x: Float, zoom: Float, show: Boolean, instant: Boolean, start: Float = x) {
        val end = if (show) 1000f else 0f
        if (instant) {
            offset.snap(0f)
            magnification.snap(0f)
            presence.snap(end)
        } else {
            val speed = offset.velocity
            offset.snap((if (placed) center else start) - x)
            offset.to(0f, speed)
            val rate = magnification.velocity
            magnification.snap(if (placed) scale - zoom * amount else 0f)
            magnification.to(0f, rate)
            presence.to(end)
        }
        placed = true
        advance(0.0, x, zoom)
    }

    fun advance(dt: Double, x: Float, zoom: Float) {
        offset.advance(dt)
        magnification.advance(dt)
        presence.advance(dt)
        center = x + offset.value
        scale = (zoom * amount + magnification.value).coerceAtLeast(0f)
    }
}

/** Nửa chiều rộng cũng là quãng đường của mỗi mép kính. */
internal class DockEdge(private val density: Float) {
    private val spring = Spring(Springs.DOCK.response, 1f)
    private var goal = 0f
    var value = 0f
        private set
    val running get() = spring.running || value != goal
    val velocity get() = spring.velocity

    fun move(target: Float, dt: Double, instant: Boolean) {
        if (instant) {
            spring.snap(target)
            value = target
        } else {
            if (target != goal) spring.to(target)
            spring.advance(dt)
            val distance = abs(target - value)
            val limit = minOf(distance / 6f, 12f * density)
            if (dt > 0.0) {
                value = if (distance < .005f) target
                    else value + (spring.value - value).coerceIn(-limit, limit)
            }
        }
        goal = target
    }
}

/** Khung ảnh con qua pivot của artwork, trong hệ tọa độ DesktopRoot. */
internal fun dockBounds(left: Float, top: Float, pivotX: Float, pivotY: Float,
                        scaleX: Float, scaleY: Float, imageX: Int, imageY: Int,
                        width: Int, height: Int, out: Box = Box()): Box =
    out.set(left + pivotX + (imageX - pivotX) * scaleX,
        top + pivotY + (imageY - pivotY) * scaleY, width * scaleX, height * scaleY)
