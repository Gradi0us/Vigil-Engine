package com.vigil.engine

import android.app.Activity
import android.app.Dialog
import android.content.DialogInterface
import android.graphics.drawable.ColorDrawable
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.Window
import android.widget.*

private typealias Choice = (GlassDialog, Int) -> Unit

/** Cùng một tấm kính cho danh sách, biểu mẫu và tiến độ. */
internal class GlassDialog(private val a: Activity) {
    private val dialog = Dialog(a).apply {
        requestWindowFeature(Window.FEATURE_NO_TITLE)
        window?.setBackgroundDrawable(ColorDrawable(0))
        window?.setDimAmount(.32f)
    }
    private fun dp(n: Int) = (n * a.resources.displayMetrics.density).toInt()
    private fun label(size: Float) = TextView(a).apply {
        textSize = size
        setTextColor(Look.TEXT)
        setPadding(0, dp(5), 0, dp(5))
        setLineSpacing(dp(2).toFloat(), 1f)
    }
    private val heading = label(20f).apply { paint.isFakeBoldText = true; visibility = View.GONE }
    private val message = label(15f).apply { visibility = View.GONE }
    private val body = LinearLayout(a).apply {
        orientation = LinearLayout.VERTICAL
        addView(heading)
        addView(message)
    }
    private val buttons = LinearLayout(a).apply { gravity = Gravity.END }
    private val actions = mutableMapOf<Int, TextView>()
    fun setTitle(s: String) = apply { heading.text = s; heading.visibility = View.VISIBLE }
    fun setMessage(s: String) = apply { message.text = s; message.visibility = View.VISIBLE }
    fun setCancelable(value: Boolean) = apply { dialog.setCancelable(value) }
    fun setOnCancelListener(f: DialogInterface.OnCancelListener) = apply { dialog.setOnCancelListener(f) }
    fun setOnDismissListener(f: DialogInterface.OnDismissListener) = apply { dialog.setOnDismissListener(f) }
    fun setView(view: View) = apply {
        fun style(v: View) {
            if (v is TextView) { v.setTextColor(Look.TEXT); v.setHintTextColor(Look.DIM) }
            if (v is ViewGroup) for (i in 0 until v.childCount) style(v.getChildAt(i))
        }
        style(view)
        body.addView(view, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(8) })
    }
    fun setItems(items: Array<String>, f: Choice) = apply {
        items.forEachIndexed { i, s ->
            body.addView(label(16f).apply {
                text = s
                gravity = Gravity.CENTER_VERTICAL
                minHeight = dp(48)
                background = Look.press(dp(12).toFloat())
                setOnClickListener { dismiss(); f(this@GlassDialog, i) }
            })
        }
    }
    fun setSingleChoiceItems(items: Array<String>, index: Int, f: Choice) = apply {
        items.forEachIndexed { i, s ->
            setView(RadioButton(a).apply {
                text = s
                isChecked = index == i
                setOnClickListener { f(this@GlassDialog, i) }
            })
        }
    }
    fun setMultiChoiceItems(items: Array<String>, checked: BooleanArray, f: (GlassDialog, Int, Boolean) -> Unit) = apply {
        items.forEachIndexed { i, s ->
            setView(CheckBox(a).apply {
                text = s
                isChecked = checked[i]
                setOnCheckedChangeListener { _, on -> f(this@GlassDialog, i, on) }
            })
        }
    }
    private fun action(id: Int, s: String, f: Choice?) = apply {
        val primary = id == DialogInterface.BUTTON_POSITIVE
        val radius = dp(18).toFloat()
        actions[id] = label(15f).apply {
            text = s
            gravity = Gravity.CENTER
            minHeight = dp(46)
            paint.isFakeBoldText = true
            setPadding(dp(10), dp(6), dp(10), dp(6))
            if (primary) setTextColor(Look.INK)
            background = Look.press(radius, Look.round(if (primary) Look.TEAL else Look.LINE, radius))
            setOnClickListener { dismiss(); f?.invoke(this@GlassDialog, id) }
        }
    }
    fun setPositiveButton(s: String, f: Choice?) = action(DialogInterface.BUTTON_POSITIVE, s, f)
    fun setNegativeButton(s: String, f: Choice?) = action(DialogInterface.BUTTON_NEGATIVE, s, f)
    fun setNeutralButton(s: String, f: Choice?) = action(DialogInterface.BUTTON_NEUTRAL, s, f)
    fun getButton(id: Int) = actions.getValue(id)
    fun dismiss() = dialog.dismiss()
    fun show() = apply {
        val panel = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(22), dp(14), dp(22), dp(16))
            Glass.on(this, (a as? DesktopActivity)?.scene ?: Scene(this), dp(26).toFloat(), 0xC0101722.toInt())
            addView(ScrollView(a).apply { addView(body) }, LinearLayout.LayoutParams(-1, -2, 1f))
            if (actions.isNotEmpty()) {
                actions.toSortedMap().values.forEach { button ->
                    buttons.addView(button, LinearLayout.LayoutParams(0, -2, 1f).apply {
                        if (buttons.childCount > 0) marginStart = dp(8)
                    })
                }
                addView(buttons, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(12) })
            }
        }
        dialog.setContentView(panel)
        val decor = a.window.decorView
        val width = minOf(dp(500), (decor.width.takeIf { it > 0 } ?: a.resources.displayMetrics.widthPixels) - dp(32))
        dialog.window?.setLayout(width.coerceAtLeast(1), -2)
        if (!a.isFinishing && !a.isDestroyed) dialog.show()
    }
}
