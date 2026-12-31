package com.vigil.engine.ui.kit

import android.content.Context
import android.graphics.Canvas
import com.vigil.engine.Look
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui

class PopButton(c: Context, val names: List<String>) : PushButton(c, names.firstOrNull().orEmpty()) {
    constructor(c: Context, names: Array<String>) : this(c, names.toList())
    private val col = Ui.colors(c)
    private val size = Ui.dp(c, Dim.SIDE_ROW / 2)
    private val menu = MenuPopup(c, emptyList())
    var onChange: ((Int) -> Unit)? = null
    var index = 0
        set(v) {
            field = v.coerceIn(0, (names.size - 1).coerceAtLeast(0))
            text = names.getOrNull(field) ?: Look.t("Trống", "Empty")
            contentDescription = text
            menu.items = names.mapIndexed { i, name ->
                MenuPopup.Item(name, checked = i == field) {
                    if (index != i) { index = i; onChange?.invoke(i) }
                }
            }
        }
    init {
        setPadding(paddingLeft, paddingTop, px(Dim.SIDE_ROW), paddingBottom)
        index = 0
        isEnabled = names.isNotEmpty()
        menu.bind(this) { index }
    }
    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        col.let { Icon.UPDOWN.draw(canvas, width - size, height / 2f, size, it.accent) }
    }
}
