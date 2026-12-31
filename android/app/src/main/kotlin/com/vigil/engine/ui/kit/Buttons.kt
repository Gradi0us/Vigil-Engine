package com.vigil.engine.ui.kit

import android.content.Context
import android.graphics.Canvas
import android.graphics.drawable.InsetDrawable
import android.text.Editable
import android.text.TextWatcher
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.inputmethod.EditorInfo
import android.widget.EditText
import android.widget.TextView
import com.vigil.engine.Look
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui

open class PushButton(c: Context, text: String, val kind: Kind = Kind.PLAIN) : TextView(c) {
    enum class Kind { PLAIN, PRIMARY, DANGER }
    init {
        val col = Ui.colors(c)
        Ui.style(this, Type.BODY, 500, if (kind == Kind.PLAIN) col.text else col.onAccent)
        val fill = when (kind) {
            Kind.PLAIN -> col.fill
            Kind.PRIMARY -> col.accent
            Kind.DANGER -> col.danger
        }
        background = InsetDrawable(rounded(fill), 0, px(4), 0, px(4))
        gravity = Gravity.CENTER
        setPadding(px(Dim.ROW_PAD), px(7), px(Dim.ROW_PAD), px(7))
        this.text = text
        interactive(text, 4f)
    }
    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        alpha = if (enabled) 1f else .45f
    }
}

open class IconButton(c: Context, icon: Icon, label: String) : View(c) {
    var icon = icon
        set(value) { field = value; invalidate() }
    var tint = Ui.colors(c).accent
        set(value) { field = value; invalidate() }
    private val side = Ui.dp(c, Dim.TITLE / 2)
    init { interactive(label) }
    override fun onMeasure(w: Int, h: Int) {
        setMeasuredDimension(resolveSize(minimumWidth, w), resolveSize(minimumHeight, h))
    }
    override fun onDraw(canvas: Canvas) {
        icon.draw(canvas, width / 2f, height / 2f, side, tint)
    }
    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        alpha = if (enabled) 1f else .4f
    }
}

class Segmented(c: Context, val names: List<String>) : KitLine(c) {
    constructor(c: Context, names: Array<String>) : this(c, names.toList())
    var onChange: ((Int) -> Unit)? = null
    var index = 0
        set(value) {
            field = value.coerceIn(0, (childCount - 1).coerceAtLeast(0))
            for (i in 0 until childCount) {
                val item = getChildAt(i)
                item.isSelected = i == field
                item.background = if (item.isSelected) chosen else null
                item.elevation = if (item.isSelected) Ui.dp(context, 2) else 0f
            }
        }
    private val chosen = InsetDrawable(rounded(Ui.colors(c).group, Dim.inner(Dim.CONTROL_R, 2f)), px(2), px(5), px(2), px(5))
    init {
        background = InsetDrawable(rounded(Ui.colors(c).fill), 0, px(3), 0, px(3))
        minimumWidth = px(Dim.HIT) * names.size
        names.forEachIndexed { i, name ->
            val cell = label(c, Type.BODY, 500).apply {
                text = name
                gravity = Gravity.CENTER
                interactive(name, 4f)
                buttonRole(android.widget.RadioButton::class.java.name)
                setPadding(px(7), px(7), px(7), px(7))
                setOnClickListener {
                    if (index != i) { index = i; onChange?.invoke(i) }
                }
                setOnKeyListener { _, code, event ->
                    if (event.action != KeyEvent.ACTION_DOWN ||
                        (code != KeyEvent.KEYCODE_DPAD_LEFT && code != KeyEvent.KEYCODE_DPAD_RIGHT)) false
                    else {
                        val next = i + if (code == KeyEvent.KEYCODE_DPAD_LEFT) -1 else 1
                        getChildAt(next)?.takeIf { it.isEnabled }?.let { it.requestFocus(); it.performClick() } != null
                    }
                }
            }
            addView(cell, LayoutParams(WRAP, WRAP, 1f))
        }
        index = 0
    }
}

class SearchField(c: Context, hint: String) : KitLine(c) {
    var onQuery: ((String) -> Unit)? = null
    val input = EditText(c)
    private val erase = IconButton(c, Icon.CLOSE, Look.t("Xóa nội dung", "Clear search"))
    init {
        val col = Ui.colors(c)
        background = InsetDrawable(rounded(col.fill), 0, px(3), 0, px(3))
        val search = IconButton(c, Icon.SEARCH, hint)
        search.tint = col.text2
        search.setOnClickListener {
            input.requestFocus()
            c.getSystemService(android.view.inputmethod.InputMethodManager::class.java)?.showSoftInput(input, 0)
        }
        addView(search)
        Ui.style(input)
        input.background = null
        input.hint = hint
        input.setHintTextColor(col.text2)
        input.setSingleLine()
        input.imeOptions = EditorInfo.IME_ACTION_SEARCH
        input.minimumHeight = px(Dim.HIT)
        input.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) = Unit
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) = Unit
            override fun afterTextChanged(s: Editable) {
                erase.visibility = if (s.isEmpty()) INVISIBLE else VISIBLE
                onQuery?.invoke(s.toString())
            }
        })
        addView(input, LayoutParams(0, WRAP, 1f))
        erase.visibility = INVISIBLE
        erase.tint = col.text2
        erase.setOnClickListener { clear(); input.requestFocus() }
        addView(erase)
        input.setOnFocusChangeListener { _, focused ->
            val border = rounded(col.fill)
            if (focused) border.setStroke(px(2), col.accent)
            background = InsetDrawable(border, 0, px(3), 0, px(3))
        }
    }
    fun clear() { input.text.clear() }
}
