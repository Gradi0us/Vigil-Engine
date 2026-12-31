package com.vigil.engine.ui.apps.settings

import android.content.Context
import android.widget.ImageView
import android.widget.LinearLayout
import com.vigil.engine.Look
import com.vigil.engine.R
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.*

internal class DeviceCard(c: Context, open: () -> Unit) : KitLine(c) {
    private val col = Ui.colors(c)
    private val selection = rounded(col.select)
    init {
        val title = Section.PC.label.text()
        val version = Look.t("Windows 10", "Windows 10")
        interactive("$title, $version")
        val pad = px(Dim.CARD_PAD)
        setPadding(pad, 0, pad, 0)
        addView(ImageView(c).apply {
            setImageResource(R.drawable.ic_vigil)
            scaleType = ImageView.ScaleType.FIT_CENTER
            setSurface(rounded(col.window, Dim.CONTROL_R))
            clipToOutline = true
        }, px(Dim.LOGO), px(Dim.LOGO))
        addView(LinearLayout(c).apply {
            orientation = VERTICAL
            setPadding(pad, 0, 0, 0)
            addView(label(c, Type.BODY, 600).apply { text = title })
            addView(label(c, Type.NOTE, 400, col.text2).apply { text = version })
        }, LayoutParams(0, WRAP, 1f))
        setOnClickListener { open() }
    }

    override fun setSelected(selected: Boolean) {
        super.setSelected(selected)
        setSurface(if (selected) selection else null)
    }
}
