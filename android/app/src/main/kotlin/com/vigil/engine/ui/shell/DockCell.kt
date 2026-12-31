package com.vigil.engine.ui.shell

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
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
import kotlin.math.roundToInt

internal class DockCell(
    a: DesktopActivity, size: Int, private val calm: Boolean,
    val key: String, title: String, val program: Program?, val section: MutableList<String>?,
    active: Boolean, private val waiting: Boolean, pic: Bitmap?, click: () -> Unit, more: () -> List<MenuItem>
) : FrameLayout(a) {
    val image = ImageView(a)
    private val preview = pic?.let { DockPreview(it.width, it.height, size) }
    val slot = preview?.slot?.roundToInt() ?: size
    val iconSize = preview?.badge?.roundToInt() ?: size
    // Ảnh thường vẫn là con trực tiếp của ô để IconFlight tính đúng điểm nắm.
    val artwork = if (pic == null) image else preview(pic)
    private val dot = if (active) Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.colors(a).text } else null
    private val dotWidth = px(4)
    private val dotHeight = px(3)
    private val dotMargin = px(1)
    var dividerAfter: View? = null
    val gap = Spring(Springs.DOCK.response, 1f)
    private val bounce = Motion(this, Springs.DOCK) { artwork.translationY = -it * size * .32f }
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

    fun indicator(color: Int) {
        if (dot == null || color == 0 || dot.color == color) return
        dot.color = color
        invalidate()
    }

    override fun dispatchDraw(canvas: Canvas) {
        super.dispatchDraw(canvas)
        val paint = dot ?: return
        val x = (width - dotWidth) / 2f
        val y = (height - dotMargin).toFloat()
        val radius = dotHeight / 2f
        canvas.drawRoundRect(x, y - dotHeight, x + dotWidth, y, radius, radius, paint)
    }

    private fun preview(pic: Bitmap): FrameLayout {
        val layout = requireNotNull(preview)
        val box = layout.image
        val group = FrameLayout(context).apply { clipChildren = false }
        val snapshot = ImageView(context).apply {
            background = rounded(Ui.colors(context).window, Dim.SPACE)
            clipToOutline = true
            elevation = px(Dim.SPACE).toFloat()
            setImageBitmap(pic)
        }
        group.addView(snapshot, LayoutParams(box.w.roundToInt().coerceAtLeast(1),
            box.h.roundToInt().coerceAtLeast(1), Gravity.CENTER))
        image.z = snapshot.z + 1
        group.addView(image, LayoutParams(iconSize, iconSize).apply {
            leftMargin = layout.badgeX.roundToInt()
            topMargin = layout.badgeY.roundToInt()
        })
        return group
    }

    init {
        interactive(title)
        clipChildren = false
        artwork.pivotX = slot / 2f
        artwork.pivotY = size.toFloat()
        addView(artwork, LayoutParams(slot, size, Gravity.CENTER))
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
