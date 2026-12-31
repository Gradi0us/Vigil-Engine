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
    val key: String, val title: String, val program: Program?, val section: MutableList<String>?,
    val pic: Bitmap?, val style: List<Any?>, val motion: DockMotion
) : FrameLayout(a) {
    val image = ImageView(a)
    private val preview = pic?.let { DockPreview(it.width, it.height, size) }
    val slot = preview?.slot?.roundToInt() ?: size
    val iconSize = preview?.badge?.roundToInt() ?: size
    // Ảnh thường vẫn là con trực tiếp của ô để IconFlight tính đúng điểm nắm.
    val artwork = if (pic == null) image else preview(pic)
    val picture: View = if (artwork is FrameLayout) artwork.getChildAt(0) else artwork
    private val dot = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.colors(a).text }
    private var active = false
    private var waiting = false
    private lateinit var click: () -> Unit
    private lateinit var more: () -> List<MenuItem>
    var masked = false
        set(value) {
            if (field == value) return
            field = value
            artwork.animate().cancel()
            if (value) artwork.alpha = 0f
            else if (calm || artwork.alpha == 1f) artwork.alpha = 1f
            else artwork.animate().alpha(1f).setDuration(90)
        }
    private val dotWidth = px(4)
    private val dotHeight = px(3)
    private val dotMargin = px(1)
    val gap = Spring(Springs.DOCK.response, 1f)
    private val bounce = Motion(this, Springs.DOCK) { artwork.translationY = -it * size * .32f }
    private val rest: () -> Unit = { bounce.to(0f) }
    val caption = label(a, Type.SECTION, 600).apply {
        text = title
        maxLines = 1
        ellipsize = android.text.TextUtils.TruncateAt.END
        maxWidth = px(200)
        background = rounded(Ui.colors(a).window, Dim.MENU_R).apply { setStroke(maxOf(1, px(Dim.HAIRLINE)), Ui.colors(a).line) }
        setPadding(px(9), px(5), px(9), px(5))
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
        alpha = 0f
    }

    fun indicator(color: Int) {
        if (color == 0 || dot.color == color) return
        dot.color = color
        invalidate()
    }

    override fun dispatchDraw(canvas: Canvas) {
        super.dispatchDraw(canvas)
        if (!active) return
        val paint = dot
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
            scaleType = ImageView.ScaleType.FIT_XY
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
    fun bind(open: Boolean, launching: Boolean, action: () -> Unit, menu: () -> List<MenuItem>) {
        click = action
        more = menu
        isEnabled = true
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_AUTO
        if (active != open) { active = open; invalidate() }
        if (waiting != launching) {
            waiting = launching
            if (!calm) bounce.to(if (launching) 1f else 0f, end = if (launching) rest else null)
        }
    }

    fun stop() { waiting = false; bounce.snap(0f) }
}
