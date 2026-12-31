package com.vigil.engine.ui.shell

import android.view.MotionEvent
import android.view.ViewConfiguration
import android.view.WindowInsets
import android.widget.FrameLayout
import com.vigil.engine.DesktopActivity
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui
import kotlin.math.abs

/** Theo dõi mép dưới ngay cả khi cửa sổ đang phủ kín màn hình. */
internal class DesktopRoot(private val a: DesktopActivity) : FrameLayout(a) {
    private val dock get() = a.apps.dock
    private val slop = ViewConfiguration.get(a).scaledTouchSlop
    private val band = Ui.px(a, Dim.ROW_PAD)
    private var edge = false
    private var swiped = false
    private var x0 = 0f
    private var y0 = 0f

    override fun onApplyWindowInsets(insets: WindowInsets): WindowInsets {
        val left = insets.displayCutout?.safeInsetLeft ?: 0
        val right = insets.displayCutout?.safeInsetRight ?: 0
        a.apps.wm.insets(left, right)
        a.apps.bar.safeMargin(maxOf(left, right))
        dock.safeMargin(maxOf(left, right))
        a.paper.insets(left, right)
        return super.onApplyWindowInsets(insets)
    }

    override fun dispatchHoverEvent(event: MotionEvent): Boolean {
        if (dock.hidden && event.actionMasked != MotionEvent.ACTION_HOVER_EXIT &&
            event.y >= height - band / 3) dock.reveal()
        return super.dispatchHoverEvent(event)
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                swiped = false
                x0 = event.x
                y0 = event.y
                edge = dock.hidden && y0 >= height - band
                if (dock.pinned && !dock.contains(x0, y0)) dock.unpin()
            }
            MotionEvent.ACTION_MOVE -> if (edge && !swiped && y0 - event.y > maxOf(slop.toFloat(), abs(event.x - x0))) {
                val action = event.action
                event.action = MotionEvent.ACTION_CANCEL
                super.dispatchTouchEvent(event)
                event.action = action
                swiped = true
                dock.reveal()
            }
            MotionEvent.ACTION_UP -> if (swiped && y0 - event.y > height * .45f) a.apps.open("start")
        }
        return swiped || super.dispatchTouchEvent(event) || edge
    }
}
