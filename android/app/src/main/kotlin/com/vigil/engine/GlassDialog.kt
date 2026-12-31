package com.vigil.engine

import android.app.Activity
import android.app.Dialog
import android.content.DialogInterface
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.drawable.ColorDrawable
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.Window
import android.view.WindowManager
import android.view.inputmethod.EditorInfo
import android.widget.*
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui

private typealias Choice = (GlassDialog, Int) -> Unit

/** Các nơi gọi cũ chỉ truyền nhãn, không truyền vai trò của hành động. */
internal fun destructiveAction(name: String) = when (name) {
    "Delete", "Xóa", "Remove", "Gỡ", "Clear", "Dọn", "Force quit", "Buộc thoát" -> true
    else -> false
}

internal class GlassDialog(private val a: Activity) {
    private val col = Ui.colors(a)
    private val dialog = Dialog(a).apply {
        requestWindowFeature(Window.FEATURE_NO_TITLE)
        window?.setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
        window?.setDimAmount(Color.alpha(col.scrim) / 255f)
        @Suppress("DEPRECATION")
        window?.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE)
    }
    private fun dp(n: Number) = Ui.px(a, n)
    private val pad = dp(Dim.GROUP_GAP)
    private val gap = dp(Dim.GAP)
    private val heading = label(a, Type.HEAD, 600).apply {
        visibility = View.GONE
        isAccessibilityHeading = true
        setPadding(0, 0, 0, gap)
    }
    private val message = label(a).apply {
        visibility = View.GONE
        setLineSpacing(0f, 1.1f)
    }
    private val body = LinearLayout(a).apply {
        orientation = LinearLayout.VERTICAL
        addView(heading, MATCH, WRAP)
        addView(message, MATCH, WRAP)
    }
    private val actions = sortedMapOf<Int, PushButton>()
    private var cancelable = true
    private var first: View? = null
    private var input: EditText? = null

    fun setTitle(s: String) = apply {
        heading.text = s
        heading.visibility = View.VISIBLE
        dialog.setTitle(s)
    }
    fun setMessage(s: String) = apply { message.text = s; message.visibility = View.VISIBLE }
    fun setCancelable(value: Boolean) = apply { cancelable = value; dialog.setCancelable(value) }
    fun setOnCancelListener(f: DialogInterface.OnCancelListener) = apply { dialog.setOnCancelListener(f) }
    fun setOnDismissListener(f: DialogInterface.OnDismissListener) = apply { dialog.setOnDismissListener(f) }

    private fun style(view: View) {
        if (view is TextView) {
            Ui.style(view)
            view.setHintTextColor(col.text2)
            if (view is EditText) {
                if (input == null) input = view
                view.imeOptions = view.imeOptions or EditorInfo.IME_FLAG_NO_EXTRACT_UI
                view.backgroundTintList = ColorStateList.valueOf(col.accent)
                view.textCursorDrawable = view.rounded(col.accent).apply { setSize(dp(Dim.FOCUS), dp(Dim.GLYPH)) }
                view.minimumHeight = dp(Dim.HIT)
            }
            if (view is Switch) {
                val states = arrayOf(intArrayOf(android.R.attr.state_checked), intArrayOf())
                view.thumbTintList = ColorStateList(states, intArrayOf(col.accent, col.text2))
                view.trackTintList = ColorStateList(states, intArrayOf(col.select, col.fill))
                view.minimumHeight = dp(Dim.HIT)
            }
        }
        if (view is ViewGroup) for (i in 0 until view.childCount) style(view.getChildAt(i))
    }

    private val custom = mutableListOf<View>()
    fun setView(view: View) = apply {
        custom.add(view)
        body.addView(view, LinearLayout.LayoutParams(MATCH, WRAP).apply { topMargin = gap })
    }
    // Tấm đã dùng phông và màu của kit, giữ nguyên phân cấp chữ.
    fun setPanel(view: View) = apply {
        body.addView(view, MATCH, WRAP)
        body.minimumWidth = dp(Dim.HIT * 10) - 2 * pad
    }
    private fun row(view: View, selected: Boolean = false) {
        if (first == null || selected) first = view
        body.addView(view, MATCH, WRAP)
    }

    fun setItems(items: Array<String>, f: Choice) = apply {
        items.forEachIndexed { i, s ->
            row(label(a).apply {
                text = s
                gravity = Gravity.CENTER_VERTICAL
                setPadding(gap, gap, gap, gap)
                interactive(s)
                setOnClickListener { dismiss(); f(this@GlassDialog, i) }
            })
        }
    }
    fun setSingleChoiceItems(items: Array<String>, index: Int, f: Choice) = apply {
        val choices = items.map { Radio(a, it) }
        choices.forEachIndexed { i, radio ->
            radio.checked = index == i
            radio.setOnClickListener {
                choices.forEach { it.checked = it === radio }
                f(this, i)
            }
            row(radio, radio.checked)
        }
    }
    fun setMultiChoiceItems(items: Array<String>, checked: BooleanArray, f: (GlassDialog, Int, Boolean) -> Unit) = apply {
        items.forEachIndexed { i, s ->
            row(Check(a, s).also {
                it.checked = checked[i]
                it.onChange = { on -> f(this, i, on) }
            })
        }
    }
    private fun action(id: Int, s: String, f: Choice?) = apply {
        val kind = when {
            id != DialogInterface.BUTTON_POSITIVE -> PushButton.Kind.PLAIN
            destructiveAction(s) -> PushButton.Kind.DANGER
            else -> PushButton.Kind.PRIMARY
        }
        actions[id] = PushButton(a, s, kind).apply {
            minWidth = dp(Dim.CONTROL * 2)
            val backgroundColor = if (kind == PushButton.Kind.DANGER) col.danger else col.accent
            if (kind != PushButton.Kind.PLAIN && Color.luminance(backgroundColor) > .18f)
                setTextColor(Look.INK)
            setOnClickListener { dismiss(); f?.invoke(this@GlassDialog, id) }
        }
    }
    fun setPositiveButton(s: String, f: Choice?) = action(DialogInterface.BUTTON_POSITIVE, s, f)
    fun setNegativeButton(s: String, f: Choice?) = action(DialogInterface.BUTTON_NEGATIVE, s, f)
    fun setNeutralButton(s: String, f: Choice?) = action(DialogInterface.BUTTON_NEUTRAL, s, f)
    fun getButton(id: Int): TextView = actions.getValue(id)
    fun dismiss() = dialog.dismiss()

    private fun keys(event: KeyEvent, default: View?): Boolean {
        val focus = dialog.currentFocus
        val target = when (event.keyCode) {
            KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BUTTON_B -> {
                if (cancelable && event.action == KeyEvent.ACTION_UP && !event.isCanceled) dialog.cancel()
                return true
            }
            KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_DPAD_CENTER -> focus?.takeIf { it.isClickable && it !is EditText } ?: default
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER -> when {
                focus is EditText && !focus.isSingleLine -> return false
                focus is EditText -> actions[DialogInterface.BUTTON_POSITIVE]
                focus?.isClickable == true -> focus
                else -> default
            }
            else -> return false
        } ?: return false
        if (event.action == KeyEvent.ACTION_UP && !event.isCanceled && target.isEnabled) target.performClick()
        return true
    }

    fun show() = apply {
        if (a.isFinishing || a.isDestroyed) return@apply
        custom.forEach(::style)
        val panel = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL
            val tint = Color.argb((218 + Ui.glassAmount(a) * 32).toInt(),
                Color.red(col.glass), Color.green(col.glass), Color.blue(col.glass))
            Glass.on(this, (a as? DesktopActivity)?.scene ?: Scene(this), Ui.dp(a, Dim.WINDOW_R), tint)
            setPadding(pad, pad, pad, gap)
            minimumWidth = dp(Dim.SIDEBAR + 2 * Dim.HIT)
        }
        val scroll = ScrollView(a).apply {
            addView(body, MATCH, WRAP)
            isVerticalScrollBarEnabled = true
        }
        panel.addView(scroll, LinearLayout.LayoutParams(MATCH, WRAP, 1f))
        if (actions.isNotEmpty()) {
            val bar = DialogActions(a)
            actions.values.forEach { bar.addView(it, WRAP, WRAP) }
            // Giữ chỗ cho ô nhập khi bàn phím mở và hàng nút phải xếp dọc.
            val footer = object : ScrollView(a) {
                override fun onMeasure(w: Int, h: Int) {
                    val bound = MeasureSpec.getSize(h)
                    val limit = maxOf(dp(Dim.HIT), bound / 2).coerceAtMost(bound)
                    super.onMeasure(w, if (MeasureSpec.getMode(h) == MeasureSpec.AT_MOST)
                        MeasureSpec.makeMeasureSpec(limit, MeasureSpec.AT_MOST) else h)
                }
            }
            footer.addView(bar, MATCH, WRAP)
            panel.addView(footer, LinearLayout.LayoutParams(MATCH, WRAP).apply { topMargin = gap })
        }
        val decor = a.window.decorView
        val available = decor.width.takeIf { it > 0 } ?: a.resources.displayMetrics.widthPixels
        val limit = minOf(dp(Dim.HIT * 10), (available - 2 * pad).coerceAtLeast(1))
        panel.measure(View.MeasureSpec.makeMeasureSpec(limit, View.MeasureSpec.AT_MOST),
            View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED))
        dialog.setContentView(panel)
        dialog.window?.setLayout(panel.measuredWidth, WRAP)
        val primary = actions[DialogInterface.BUTTON_POSITIVE]
        val safe = if (primary?.kind == PushButton.Kind.DANGER) actions[DialogInterface.BUTTON_NEGATIVE] else primary
        val default = first ?: safe ?: actions.values.firstOrNull()
        dialog.setOnKeyListener { _, _, event -> keys(event, default) }
        dialog.show()
        if (!panel.isInTouchMode) (input ?: default)?.requestFocus()
    }
}
