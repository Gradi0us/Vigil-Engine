package com.vigil.engine.ui.kit

import android.content.Context
import android.graphics.Canvas
import android.graphics.ColorFilter
import android.graphics.Paint
import android.graphics.PixelFormat
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.LinearLayout
import android.widget.TextView
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui

internal const val WRAP = ViewGroup.LayoutParams.WRAP_CONTENT
internal const val MATCH = ViewGroup.LayoutParams.MATCH_PARENT
internal fun View.px(dp: Number) = Ui.px(context, dp)
/** InsetDrawable có thể tự thay khoảng đệm, kể cả khi đổi trạng thái. */
internal fun View.setSurface(drawable: Drawable?) {
    if (background === drawable) return
    val relative = isPaddingRelative
    val left = if (relative) paddingStart else paddingLeft
    val right = if (relative) paddingEnd else paddingRight
    val top = paddingTop
    val bottom = paddingBottom
    background = drawable
    if (relative) setPaddingRelative(left, top, right, bottom)
    else setPadding(left, top, right, bottom)
}

internal fun View.rounded(color: Int, r: Float = Dim.CONTROL_R) = GradientDrawable().also {
    it.setColor(color)
    it.cornerRadius = Ui.dp(context, r)
}
internal fun label(c: Context, size: Float = Type.BODY, weight: Int = 400, color: Int = Ui.colors(c).text) =
    Ui.style(TextView(c), size, weight, color)

internal fun View.buttonRole(role: String = android.widget.Button::class.java.name) {
    accessibilityDelegate = object : View.AccessibilityDelegate() {
        override fun onInitializeAccessibilityNodeInfo(host: View, info: AccessibilityNodeInfo) {
            super.onInitializeAccessibilityNodeInfo(host, info)
            info.className = role
            if (role == android.widget.RadioButton::class.java.name || role == android.widget.CheckBox::class.java.name) {
                info.isCheckable = true
                info.isChecked = host.isSelected
            }
        }
    }
}

private class Feedback(private val view: View, radius: Float, inset: Float, offset: Float) : Drawable() {
    private val col = Ui.colors(view.context)
    private val r = Ui.dp(view.context, radius)
    private val gap = Ui.dp(view.context, inset)
    private val shift = Ui.dp(view.context, offset)
    private val p = Paint(Paint.ANTI_ALIAS_FLAG).apply { strokeWidth = Ui.dp(view.context, Dim.FOCUS) }
    override fun isStateful() = true
    override fun onStateChange(state: IntArray): Boolean { invalidateSelf(); return true }
    override fun draw(canvas: Canvas) {
        if (!view.isEnabled) return
        val w = bounds.width().toFloat()
        val h = bounds.height().toFloat()
        val left = if (shift > 0) 2 * shift else 0f
        val right = if (shift < 0) w + 2 * shift else w
        if (view.isPressed || view.isHovered) {
            p.style = Paint.Style.FILL
            // Trên kính chỉ phủ nhẹ vì lớp này nằm trên cả chữ và biểu tượng.
            if (view.parent is Sidebar) {
                p.color = col.hover
                if (!view.isPressed) p.alpha /= 2
            } else p.color = if (view.isPressed) col.press else col.hover
            canvas.drawRoundRect(left, gap, right, h - gap, r, r, p)
        }
        if (view.isFocused && !view.isInTouchMode) {
            p.style = Paint.Style.STROKE
            p.color = if (view is PushButton && view.kind != PushButton.Kind.PLAIN ||
                view.isSelected && view is KitLine) col.onAccent else col.accent
            val s = p.strokeWidth / 2
            canvas.drawRoundRect(left + s, gap + s, right - s, h - gap - s, r, r, p)
        }
    }
    override fun setAlpha(alpha: Int) { p.alpha = alpha }
    override fun setColorFilter(colorFilter: ColorFilter?) { p.colorFilter = colorFilter }
    @Deprecated("Drawable") override fun getOpacity() = PixelFormat.TRANSLUCENT
}

internal fun View.interactive(description: CharSequence, inset: Float = 0f, offset: Float = 0f) {
    minimumHeight = maxOf(minimumHeight, px(Dim.HIT))
    minimumWidth = maxOf(minimumWidth, px(Dim.HIT))
    contentDescription = description
    isClickable = true
    isFocusable = true
    defaultFocusHighlightEnabled = false
    foreground = Feedback(this, Dim.CONTROL_R, inset, offset)
    buttonRole()
}

/** Khi bật lại khung, giữ nguyên các con vốn đã khóa. */
open class KitLine(c: Context) : LinearLayout(c) {
    private val resume = ArrayList<View>()
    init {
        gravity = Gravity.CENTER_VERTICAL
        isBaselineAligned = false
    }
    override fun setEnabled(enabled: Boolean) {
        if (enabled == isEnabled) return
        super.setEnabled(enabled)
        if (enabled) {
            for (child in resume) child.isEnabled = true
            resume.clear()
        } else lock(this)
        alpha = if (enabled) 1f else .55f
    }
    private fun lock(group: ViewGroup) {
        for (i in 0 until group.childCount) {
            val child = group.getChildAt(i)
            if (child.isEnabled) {
                resume.add(child)
                val opacity = child.alpha
                child.isEnabled = false
                child.alpha = opacity
                if (child is ViewGroup && child !is KitLine) lock(child)
            }
        }
    }
    override fun onViewAdded(child: View) {
        super.onViewAdded(child)
        if (!isEnabled) lock(this)
    }
}

internal fun KeyEvent.confirm() = keyCode == KeyEvent.KEYCODE_ENTER ||
    keyCode == KeyEvent.KEYCODE_NUMPAD_ENTER || keyCode == KeyEvent.KEYCODE_DPAD_CENTER ||
    keyCode == KeyEvent.KEYCODE_SPACE
