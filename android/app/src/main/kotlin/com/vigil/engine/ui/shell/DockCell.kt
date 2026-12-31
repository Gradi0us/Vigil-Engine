package com.vigil.engine.ui.shell

import android.graphics.Bitmap
import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import com.vigil.engine.DesktopActivity
import com.vigil.engine.Program
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui
import kotlin.math.roundToInt

internal class DockCell(
    a: DesktopActivity, size: Int, private val calm: Boolean,
    val key: String, val title: String, val program: Program?, val section: MutableList<String>?,
    active: Boolean, private val waiting: Boolean, click: () -> Unit, more: () -> List<MenuItem>
) : FrameLayout(a) {
    private val group = FrameLayout(a).apply { clipChildren = false }
    private val dot = if (active) View(a) else null
    val image = ImageView(a)
    var slot = size
        private set
    private var indicatorColor = 0
    fun indicator(color: Int) {
        if (dot == null || indicatorColor == color) return
        indicatorColor = color
        dot.background = rounded(color)
    }

    fun preview(pic: Bitmap, size: Int): ImageView {
        val layout = DockPreview(pic.width, pic.height, size)
        val box = layout.image
        slot = layout.slot.roundToInt()
        group.layoutParams.width = slot
        group.pivotX = slot / 2f
        image.layoutParams = LayoutParams(box.w.roundToInt().coerceAtLeast(1),
            box.h.roundToInt().coerceAtLeast(1), Gravity.CENTER)
        image.background = rounded(Ui.colors(context).window, Dim.SPACE)
        image.clipToOutline = true
        image.elevation = px(Dim.SPACE).toFloat()
        image.setImageBitmap(pic)
        val badge = ImageView(context).apply { z = image.z + 1 }
        val d = layout.badge.roundToInt()
        group.addView(badge, LayoutParams(d, d).apply {
            leftMargin = layout.badgeX.roundToInt()
            topMargin = layout.badgeY.roundToInt()
        })
        return badge
    }
    private val swell = Motion(group, Springs.DOCK) {
        group.scaleX = it
        group.scaleY = it
    }
    private val bounce = Motion(this, Springs.DOCK) { group.translationY = -it * size * .32f }
    private val rest: () -> Unit = { bounce.to(0f) }
    private val offset = Motion(group, Springs.DOCK) { group.translationX = it }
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
        group.pivotX = size/2f
        group.pivotY = size.toFloat()
        addView(group, LayoutParams(size, size, Gravity.CENTER))
        group.addView(image, size, size)
        swell.snap(1f)
        if (dot != null) addView(dot,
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
