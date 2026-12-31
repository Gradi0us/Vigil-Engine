package com.vigil.engine.ui.shell

import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import com.vigil.engine.DesktopActivity
import com.vigil.engine.Program
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.Ui

internal class DockCell(
    a: DesktopActivity, size: Int, private val calm: Boolean,
    val key: String, val title: String, val program: Program?, val section: MutableList<String>?,
    active: Boolean, private val waiting: Boolean, click: () -> Unit, more: () -> List<MenuItem>
) : FrameLayout(a) {
    val image = ImageView(a)
    private val swell = Motion(image, Springs.DOCK) {
        image.scaleX = it
        image.scaleY = it
    }
    private val bounce = Motion(this, Springs.DOCK) { image.translationY = -it * size * .32f }
    private val rest: () -> Unit = { bounce.to(0f) }
    private val offset = Motion(image, Springs.DOCK) { image.translationX = it }
    private var scale = 1f
    private var shift = 0f
    fun target(k: Float, dx: Float = 0f) {
        if (calm) return
        if (scale != k) { scale = k; swell.to(k) }
        if (shift != dx) { shift = dx; offset.to(dx) }
    }
    init {
        interactive(title)
        clipChildren = false
        image.pivotX = size/2f
        image.pivotY = size.toFloat()
        addView(image, LayoutParams(size, size, Gravity.CENTER))
        swell.snap(1f)
        if (active) addView(View(a).apply { background = rounded(Ui.colors(a).text) },
            LayoutParams(px(4), px(3), Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply { bottomMargin = px(1) })
        setOnClickListener { click() }
        setOnLongClickListener {
            val items = more()
            if (items.isNotEmpty()) a.apps.popup(it, items)
            items.isNotEmpty()
        }
    }
    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        if (waiting && !calm) bounce.to(1f, end = rest)
    }
    fun stop() { bounce.stop(); swell.stop(); offset.stop() }
}
