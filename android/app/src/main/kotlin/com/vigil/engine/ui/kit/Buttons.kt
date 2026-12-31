package com.vigil.engine.ui.kit

import android.content.Context
import android.graphics.Canvas
import android.graphics.Rect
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
        setSurface(InsetDrawable(rounded(fill), 0, px(Dim.CONTROL_INSET), 0, px(Dim.CONTROL_INSET)))
        gravity = Gravity.CENTER
        setPadding(px(Dim.ROW_PAD), px(Dim.GAP), px(Dim.ROW_PAD), px(Dim.GAP))
        this.text = text
        interactive(text, Dim.CONTROL_INSET)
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
    private val col = Ui.colors(c)
    private val side = Ui.dp(c, Dim.GLYPH)
    private var shift = 0f
    internal fun navigation(back: Boolean) {
        val offset = if (back) Dim.NAV_INSET else -Dim.NAV_INSET
        shift = Ui.dp(context, offset)
        tint = col.text
        interactive(contentDescription, Dim.NAV_INSET, offset)
    }
    init { interactive(label) }
    override fun onMeasure(w: Int, h: Int) {
        setMeasuredDimension(resolveSize(minimumWidth, w), resolveSize(minimumHeight, h))
    }
    override fun onDraw(canvas: Canvas) {
        icon.draw(canvas, width / 2f + shift, height / 2f, side, if (isEnabled) tint else col.text2)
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
                item.setSurface(if (item.isSelected) chosen[i] else null)
                item.elevation = if (item.isSelected) Ui.dp(context, Dim.STROKE) else 0f
            }
        }
    private val chosen = List(names.size) {
        val gap = px(Dim.STROKE)
        val vertical = gap + px(Dim.CONTROL_INSET)
        InsetDrawable(rounded(Ui.colors(c).group, Dim.inner(Dim.CONTROL_R, Dim.STROKE)),
            gap, vertical, gap, vertical)
    }
    init {
        val inset = px(Dim.CONTROL_INSET)
        setSurface(InsetDrawable(rounded(Ui.colors(c).fill), 0, inset, 0, inset))
        minimumWidth = px(Dim.HIT) * names.size
        names.forEachIndexed { i, name ->
            val cell = label(c, Type.BODY, 500).apply {
                text = name
                gravity = Gravity.CENTER
                interactive(name, Dim.CONTROL_INSET)
                buttonRole(android.widget.RadioButton::class.java.name)
                setPadding(px(Dim.GAP), px(Dim.GAP), px(Dim.GAP), px(Dim.GAP))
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
    private val col = Ui.colors(c)
    private val erase = IconButton(c, Icon.CLOSE, Look.t("Xóa nội dung", "Clear search"))
    private val glass = Ui.dp(c, Dim.SEARCH_ICON)
    private val center = px(Dim.GAP) + glass / 2
    private val border = rounded(col.fill)

    init {
        val inset = px(Dim.CONTROL_INSET)
        setSurface(InsetDrawable(border, 0, inset, 0, inset))
        Ui.style(input)
        input.setSurface(null)
        input.setSingleLine()
        input.gravity = Gravity.START or Gravity.CENTER_VERTICAL
        input.setPadding(px(Dim.SEARCH_START), 0, px(Dim.GAP), 0)
        input.hint = hint
        input.contentDescription = hint
        input.setHintTextColor(col.text2)
        input.textCursorDrawable = rounded(col.accent).apply { setSize(px(Dim.FOCUS), px(Dim.SEARCH_ICON)) }
        input.imeOptions = EditorInfo.IME_ACTION_SEARCH or EditorInfo.IME_FLAG_NO_EXTRACT_UI
        input.minimumHeight = px(Dim.HIT)
        input.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) = Unit
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) = Unit
            override fun afterTextChanged(s: Editable) {
                erase.visibility = if (s.isEmpty()) GONE else VISIBLE
                onQuery?.invoke(s.toString())
            }
        })
        addView(input, LayoutParams(0, px(Dim.HIT), 1f))
        erase.visibility = GONE
        erase.tint = col.text2
        erase.setOnClickListener { clear(); input.requestFocus() }
        addView(erase)
        input.setOnFocusChangeListener { _, focused ->
            border.setStroke(if (focused) px(Dim.FOCUS) else 0, col.accent)
        }
    }

    // Cửa sổ mở không tự đưa con trỏ vào ô tìm. Tab vẫn đến trực tiếp ô nhập.
    override fun focusableViewAvailable(v: View) {
        if (v !== input) super.focusableViewAvailable(v)
    }
    override fun onRequestFocusInDescendants(direction: Int, rect: Rect?) = false
    override fun restoreDefaultFocus() = false

    override fun dispatchDraw(canvas: Canvas) {
        super.dispatchDraw(canvas)
        Icon.SEARCH.draw(canvas, center, height / 2f, glass, col.text2)
    }

    fun clear() { input.text.clear() }
}
