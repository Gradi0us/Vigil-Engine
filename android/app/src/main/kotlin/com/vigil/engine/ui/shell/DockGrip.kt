package com.vigil.engine.ui.shell

import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.widget.FrameLayout
import com.vigil.engine.DesktopActivity
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui
import kotlin.math.abs

internal class DockGrip(
    a: DesktopActivity, private val reveal: () -> Unit, private val launch: () -> Unit
) : FrameLayout(a) {
    private val slop = ViewConfiguration.get(a).scaledTouchSlop
    private var x0 = 0f
    private var y0 = 0f
    private var swiped = false

    override fun onTouchEvent(e: MotionEvent): Boolean {
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                x0 = e.rawX
                y0 = e.rawY
                swiped = false
            }
            MotionEvent.ACTION_MOVE, MotionEvent.ACTION_UP -> {
                val dy = y0 - e.rawY
                if (!swiped && dy > maxOf(slop.toFloat(), abs(e.rawX - x0))) {
                    swiped = true
                    isPressed = false
                    reveal()
                }
                if (swiped && e.actionMasked == MotionEvent.ACTION_UP && dy > rootView.height * .45f)
                    launch()
            }
        }
        return swiped || super.onTouchEvent(e)
    }

    init {
        addView(View(a).apply { background = rounded(Ui.colors(a).onAccent); alpha = .65f },
            LayoutParams(px(48), px(3), Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply { bottomMargin = px(Dim.SEARCH_GAP) })
        visibility = GONE
        interactive(t("Hiện Dock", "Show Dock"))
        setOnClickListener { reveal() }
        setOnHoverListener { _, e ->
            if (e.actionMasked == MotionEvent.ACTION_HOVER_ENTER) reveal()
            false
        }
    }
}
