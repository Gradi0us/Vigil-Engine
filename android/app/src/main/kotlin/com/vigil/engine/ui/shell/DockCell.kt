package com.vigil.engine.ui.shell

import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import com.vigil.engine.ui.motion.Spring
import com.vigil.engine.DesktopActivity
import com.vigil.engine.Program
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.*

internal class DockCell(
    a: DesktopActivity, size: Int, private val calm: Boolean,
    val key: String, val title: String, val program: Program?, val section: MutableList<String>?,
    active: Boolean, private val waiting: Boolean, click: () -> Unit, more: () -> List<MenuItem>
) : FrameLayout(a) {
    val image = ImageView(a)
    var dividerAfter: View? = null
    val gap = Spring(Springs.DOCK.response, 1f)
    private val bounce = Motion(this, Springs.DOCK) { image.translationY = -it * size * .32f }
    private val rest: () -> Unit = { bounce.to(0f) }
    val caption = label(a, Type.SECTION, 600).apply {
        text = title
        maxLines = 1
        ellipsize = android.text.TextUtils.TruncateAt.END
        maxWidth = px(200)
        background = rounded(Ui.colors(a).window, Dim.MENU_R)
        setPadding(px(9), px(5), px(9), px(5))
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
        alpha = 0f
    }
    init {
        interactive(title)
        clipChildren = false
        image.pivotX = size/2f
        image.pivotY = size.toFloat()
        addView(image, LayoutParams(size, size, Gravity.CENTER))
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
    fun stop() { bounce.stop() }
}
