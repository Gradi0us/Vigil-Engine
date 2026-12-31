package com.vigil.engine.ui.kit

import android.content.Context
import android.view.Gravity
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import com.vigil.engine.Look
import com.vigil.engine.ui.glass.Backdrop
import com.vigil.engine.ui.glass.GlassPane
import com.vigil.engine.ui.glass.GlassStyle
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui
import kotlin.math.abs

/** Đo nhãn trước để không ép nút cuối về chiều rộng 0 khi phông lớn. */
internal class DialogActions(c: Context) : KitLine(c) {
    private val gap = px(Dim.GAP)
    init { gravity = Gravity.END or Gravity.CENTER_VERTICAL }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val natural = MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED)
        var width = 0
        for (i in 0 until childCount) {
            val child = getChildAt(i)
            child.measure(natural, natural)
            width += child.measuredWidth + if (i == 0) 0 else gap
        }
        val stack = MeasureSpec.getMode(widthMeasureSpec) != MeasureSpec.UNSPECIFIED &&
            width > MeasureSpec.getSize(widthMeasureSpec) - paddingLeft - paddingRight
        orientation = if (stack) VERTICAL else HORIZONTAL
        for (i in 0 until childCount) {
            (getChildAt(i).layoutParams as LayoutParams).leftMargin = if (!stack && i > 0) gap else 0
        }
        super.onMeasure(widthMeasureSpec, heightMeasureSpec)
    }
}

open class Sheet(
    c: Context, title: String, content: View,
    confirm: String = Look.t("Xong", "Done"), cancel: String = Look.t("Hủy", "Cancel"),
    kind: PushButton.Kind = PushButton.Kind.PRIMARY
) : FrameLayout(c) {
    private val col = Ui.colors(c)
    private val pad = px(Dim.ROW_PAD)
    private val panel = KitLine(c)
    private val primary = PushButton(c, confirm, kind)
    private val secondary = PushButton(c, cancel)
    private val calm = Ui.calm(c)
    private val slide = Move(this, .3f, 1f) { panel.translationY = (it - 1f) * panel.height }
    private var previous: View? = null
    private var hiding = false
    private var started = false
    var onConfirm: (() -> Unit)? = null
    var onCancel: (() -> Unit)? = null
    init {
        setBackgroundColor(col.scrim)
        isClickable = true
        isFocusableInTouchMode = true
        accessibilityPaneTitle = title
        elevation = Ui.dp(c, Dim.TITLE)
        panel.orientation = LinearLayout.VERTICAL
        panel.setSurface(rounded(col.group, Dim.WINDOW_R))
        panel.elevation = Ui.dp(c, Dim.MENU_R)
        panel.isClickable = true
        panel.setPadding(pad, pad, pad, pad)
        panel.addView(label(c, Type.HEAD, 600).apply {
            text = title
            isAccessibilityHeading = true
            setPadding(0, 0, 0, pad)
        }, MATCH, WRAP)
        val body = ScrollView(c)
        body.addView(content, MATCH, WRAP)
        panel.addView(body, LinearLayout.LayoutParams(MATCH, WRAP, 1f))
        val actions = DialogActions(c)
        actions.setPadding(0, pad, 0, 0)
        actions.addView(secondary, WRAP, WRAP)
        actions.addView(primary, WRAP, WRAP)
        panel.addView(actions, MATCH, WRAP)
        primary.setOnClickListener { dismiss(true) }
        secondary.setOnClickListener { dismiss() }
        addView(panel, LayoutParams(px(Dim.SIDEBAR * 2), WRAP, Gravity.TOP or Gravity.CENTER_HORIZONTAL))
    }
    fun show(host: FrameLayout, titleHeight: Int = px(Dim.TITLE)) {
        if (parent != null || !isEnabled) return
        previous = host.findFocus()
        hiding = false
        started = false
        alpha = if (calm) 0f else 1f
        panel.layoutParams.width = minOf(px(Dim.SIDEBAR * 2), (host.width - 2*pad).coerceAtLeast(0))
        host.addView(this, LayoutParams(MATCH, MATCH).apply { topMargin = titleHeight })
        requestFocus()
        if (!isInTouchMode) primary.requestFocus()
    }
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        super.onLayout(changed, l, t, r, b)
        if (!started) {
            started = true
            if (calm) animate().alpha(1f).setDuration(150).start()
            else { slide.snap(0f); slide.to(1f) }
        }
    }
    fun dismiss(accepted: Boolean = false) {
        if (parent == null || hiding) return
        hiding = true
        val target = previous
        val callback = if (accepted) onConfirm else onCancel
        val done = Runnable {
            (parent as? FrameLayout)?.removeView(this)
            target?.requestFocus()
            callback?.invoke()
        }
        if (calm) fadeAway(done) else slide.to(0f) { done.run() }
    }
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (hiding || !isEnabled) return true
        if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) {
            when (event.keyCode) {
                KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_BUTTON_B -> {
                    dismiss()
                    return true
                }
                KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER, KeyEvent.KEYCODE_BUTTON_A -> {
                    val focus = findFocus()
                    if (focus is android.widget.EditText && !focus.isSingleLine &&
                        event.keyCode != KeyEvent.KEYCODE_BUTTON_A) return super.dispatchKeyEvent(event)
                    if (focus?.isClickable == true && focus !is android.widget.EditText) focus.performClick()
                    else primary.performClick()
                    return true
                }
                KeyEvent.KEYCODE_TAB -> {
                    val dir = if (event.isShiftPressed) FOCUS_BACKWARD else FOCUS_FORWARD
                    val candidates = panel.getFocusables(dir)
                    val count = candidates.size
                    if (count > 0) {
                        val at = candidates.indexOf(findFocus())
                        val step = if (event.isShiftPressed) -1 else 1
                        candidates[(at + step + count) % count].requestFocus()
                    }
                    return true
                }
            }
        }
        return super.dispatchKeyEvent(event)
    }
    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        panel.isEnabled = enabled
    }
    override fun onDetachedFromWindow() {
        animate().cancel()
        previous = null
        super.onDetachedFromWindow()
    }
}

class Alert(
    c: Context, title: String, message: String,
    confirm: String = Look.t("Đồng ý", "OK"), cancel: String = Look.t("Hủy", "Cancel"),
    danger: Boolean = false
) : Sheet(c, title, label(c).apply { text = message }, confirm, cancel,
    if (danger) PushButton.Kind.DANGER else PushButton.Kind.PRIMARY)

class Notice(c: Context, title: String, message: String, vararg behind: Backdrop) :
    GlassPane(c, GlassStyle.PANEL, *behind) {
    private val pad = px(Dim.ROW_PAD)
    private val slop = ViewConfiguration.get(c).scaledTouchSlop
    private val calm = Ui.calm(c)
    private val move = Move(this, .28f, 1f) { translationX = it * (width + pad) }
    private var down = 0f
    private var swiping = false
    private var started = false
    private var hiding = false
    private val body = KitLine(c)
    private val close = IconButton(c, Icon.CLOSE, Look.t("Bỏ thông báo", "Dismiss notification"))
    var onDismiss: (() -> Unit)? = null
    init {
        val words = LinearLayout(c).apply {
            orientation = LinearLayout.VERTICAL
            addView(label(c, Type.BODY, 600).apply { text = title })
            addView(label(c, Type.NOTE, 400, Ui.colors(c).text2).apply { text = message })
        }
        body.setPadding(pad, pad, pad, pad)
        body.addView(words, LinearLayout.LayoutParams(0, WRAP, 1f))
        body.addView(close)
        close.setOnClickListener { dismiss() }
        addView(body, MATCH, WRAP)
        accessibilityLiveRegion = ACCESSIBILITY_LIVE_REGION_POLITE
        isClickable = true
        setOnClickListener { dismiss() }
        interactive(Look.t("Bỏ thông báo", "Dismiss notification") + " · " + title + " · " + message)
    }
    fun show(host: FrameLayout) {
        if (parent != null || !isEnabled) return
        started = false
        hiding = false
        alpha = if (calm) 0f else 1f
        host.addView(this, LayoutParams(minOf(px(Dim.SIDEBAR * 1.7f), host.width - 2*pad), WRAP,
            Gravity.TOP or Gravity.END).apply { topMargin = pad; marginEnd = pad })
    }
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        super.onLayout(changed, l, t, r, b)
        if (!started) {
            started = true
            if (calm) animate().alpha(1f).setDuration(150).start()
            else { move.snap(1f); move.to(0f) }
        }
    }
    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (!isEnabled || hiding) return false
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                down = event.rawX - translationX
                swiping = false
                isPressed = true
            }
            MotionEvent.ACTION_MOVE -> {
                val dx = event.rawX - down
                if (abs(dx) > slop) swiping = true
                if (swiping) move.snap(fraction(dx / (width + pad)))
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                isPressed = false
                if (event.actionMasked == MotionEvent.ACTION_UP && !swiping) performClick()
                else if (event.actionMasked == MotionEvent.ACTION_UP && move.value > .32f) dismiss()
                else move.to(0f)
            }
        }
        return true
    }
    fun dismiss() {
        if (parent == null || hiding) return
        hiding = true
        val end = Runnable {
            (parent as? FrameLayout)?.removeView(this)
            onDismiss?.invoke()
        }
        if (calm) fadeAway(end) else move.to(1f) { end.run() }
    }
    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        body.isEnabled = enabled
    }
    override fun onDetachedFromWindow() {
        animate().cancel()
        super.onDetachedFromWindow()
    }
}
