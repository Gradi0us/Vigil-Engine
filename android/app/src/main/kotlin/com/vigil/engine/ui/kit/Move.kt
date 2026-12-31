package com.vigil.engine.ui.kit

import android.view.View
import com.vigil.engine.Spring
import com.vigil.engine.ui.theme.Ui

/** Giữ mọi chuyển động và việc thu hồi lịch vẽ ở cùng một chỗ. */
internal class Move(
    private val view: View, response: Float = .25f, damping: Float = .7f,
    update: (Float) -> Unit
) : View.OnAttachStateChangeListener {
    private val spring = Spring(view, response, damping, update)
    val calm = Ui.calm(view.context)
    private var target = 0f
    val value get() = spring.now
    init { view.addOnAttachStateChangeListener(this) }
    fun snap(x: Float) {
        target = x
        spring.halt()
        spring.jump(x)
    }
    fun to(x: Float, velocity: Float = Float.NaN, end: (() -> Unit)? = null) {
        target = x
        if (!view.isAttachedToWindow || view.width == 0) {
            snap(x)
            end?.invoke()
        } else if (calm) {
            snap(x)
            view.animate().cancel()
            view.alpha = if (view.alpha == 1f) .65f else view.alpha
            view.animate().alpha(1f).setDuration(150).withEndAction(end?.let { Runnable(it) }).start()
        } else if (velocity.isNaN()) spring.go(x, end = end)
        else spring.go(x, velocity, end)
    }
    override fun onViewAttachedToWindow(v: View) = Unit
    override fun onViewDetachedFromWindow(v: View) {
        view.animate().cancel()
        snap(target)
    }
}

internal fun View.fadeAway(end: Runnable) {
    animate().cancel()
    animate().alpha(0f).setDuration(150).withEndAction(end).start()
}
