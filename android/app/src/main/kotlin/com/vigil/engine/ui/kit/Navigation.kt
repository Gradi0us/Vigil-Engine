package com.vigil.engine.ui.kit

import android.content.Context
import android.graphics.drawable.InsetDrawable
import android.text.TextUtils
import android.view.View
import android.widget.LinearLayout
import com.vigil.engine.Look
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui

class Sidebar(c: Context) : KitLine(c) {
    data class Item(val id: String, val icon: Icon, val tint: Int, val title: String, val badge: String? = null)
    private val col = Ui.colors(c)
    var plain = true
        set(value) {
            if (field == value) return
            field = value
            rebuild()
        }
    var items: List<Item> = emptyList()
        set(v) { field = v; rebuild() }
    private fun rebuild() {
        removeAllViews()
        for (item in items) addView(Entry(item), MATCH, WRAP)
        refresh()
    }
    var selected: String? = null
        set(v) { field = v; refresh() }
    var active = true
        set(v) { field = v; refresh() }
    var onSelect: ((String) -> Unit)? = null
    init {
        orientation = VERTICAL
        setBackgroundColor(col.sidebar)
        minimumWidth = px(Dim.SIDEBAR)
        val pad = px(Dim.GAP)
        setPadding(pad, pad, pad, pad)
    }
    private fun refresh() {
        for (i in 0 until childCount) (getChildAt(i) as Entry).refresh()
    }
    private inner class Entry(private val item: Item) : KitLine(this@Sidebar.context) {
        private val name = label(context)
        private val count = label(context, Type.NOTE, 600)
        private val inset = Dim.SIDE_INSET
        private val selection = rounded(col.accent)
        private val highlight = InsetDrawable(selection, 0, px(inset), 0, px(inset))
        private val emblem = Emblem(context, item.icon, if (plain) null else item.tint)
        init {
            interactive(listOfNotNull(item.title, item.badge).joinToString(", "), inset)
            val pad = px(Dim.GAP)
            setPadding(pad, 0, pad, 0)
            addView(emblem, px(Dim.SIDE_ICON), px(Dim.SIDE_ICON))
            name.text = item.title
            name.maxLines = 1
            name.ellipsize = TextUtils.TruncateAt.END
            name.setPadding(pad, 0, 0, 0)
            addView(name, LayoutParams(0, WRAP, 1f))
            if (!item.badge.isNullOrEmpty()) {
                count.text = item.badge
                count.setPadding(pad, 0, pad, 0)
                count.setSurface(rounded(col.select))
                addView(count)
            }
            setOnClickListener {
                selected = item.id
                onSelect?.invoke(item.id)
            }
        }
        fun refresh() {
            isSelected = item.id == selected
            val front = isSelected && active
            if (isSelected) selection.setColor(if (front) col.accent else col.select)
            setSurface(if (isSelected) highlight else null)
            emblem.tint = if (front) col.onAccent else col.accent
            name.setTextColor(if (front) col.onAccent else col.text)
            count.setTextColor(if (front) col.onAccent else col.text2)
        }
    }
}

class Toolbar(c: Context) : KitLine(c) {
    private val prev = IconButton(c, Icon.CHEVRON_LEFT, Look.t("Quay lại", "Back"))
    private val next = IconButton(c, Icon.CHEVRON_RIGHT, Look.t("Tiến tới", "Forward"))
    private val heading = label(c, Type.HEAD, 600)
    private val sub = label(c, Type.NOTE, 400, Ui.colors(c).text2)
    val actions = KitLine(c)
    var back: (() -> Unit)? = null
        set(v) { field = v; prev.isEnabled = isEnabled && v != null }
    var forward: (() -> Unit)? = null
        set(v) { field = v; next.isEnabled = isEnabled && v != null }
    var title = ""
        set(v) { field = v; heading.text = v }
    var subtitle = ""
        set(v) { field = v; sub.text = v; sub.visibility = if (v.isBlank()) GONE else VISIBLE }
    fun addRight(view: View) { actions.addView(view, WRAP, WRAP) }
    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        prev.isEnabled = enabled && back != null
        next.isEnabled = enabled && forward != null
    }
    init {
        minimumHeight = px(Dim.TITLE)
        prev.navigation(true)
        next.navigation(false)
        prev.setOnClickListener { back?.invoke() }
        next.setOnClickListener { forward?.invoke() }
        back = null
        forward = null
        subtitle = ""
        addView(prev)
        addView(next)
        val stack = LinearLayout(c).apply {
            orientation = VERTICAL
            setPadding(0, 0, px(Dim.GAP), 0)
            for (v in arrayOf(heading, sub)) {
                v.maxLines = 1
                v.ellipsize = TextUtils.TruncateAt.END
                addView(v)
            }
        }
        heading.isAccessibilityHeading = true
        addView(stack, LayoutParams(0, WRAP, 1f))
        addView(actions)
    }
}
