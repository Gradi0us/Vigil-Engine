package com.vigil.engine.ui.shell

import android.view.MotionEvent
import android.widget.FrameLayout
import com.vigil.engine.DesktopActivity

internal class DesktopRoot(private val a: DesktopActivity) : FrameLayout(a) {
    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        if (event.actionMasked == MotionEvent.ACTION_DOWN) {
            val dock = a.apps.dock
            if (dock.pinned && !dock.contains(event.x, event.y)) dock.unpin()
        }
        return super.dispatchTouchEvent(event)
    }
}
