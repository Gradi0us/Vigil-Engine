package com.vigil.engine.ui.apps.settings

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.InsetDrawable
import android.text.TextUtils
import android.view.Gravity
import android.view.View
import android.widget.LinearLayout
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.*

private fun blend(a: Int, b: Int, amount: Float): Int {
    fun mix(x: Int, y: Int) = (x + (y - x) * amount).toInt()
    return Color.rgb(mix(Color.red(a), Color.red(b)), mix(Color.green(a), Color.green(b)),
        mix(Color.blue(a), Color.blue(b)))
}

private class Badge(c: Context, private val glyph: Icon, accent: Accent) : View(c) {
    private val ink = Ui.colors(c).onAccent
    init {
        val base = SidebarColors(Ui.colors(c)).plate(accent.light, 3.6)
        setSurface(GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
            intArrayOf(blend(base, ink, .17f), base, blend(base, Color.BLACK, .16f))).apply {
            cornerRadius = Ui.dp(c, if (glyph == Icon.LAYERS) Dim.GROUP_R else Dim.CONTROL_R)
            setStroke(maxOf(1, px(Dim.HAIRLINE)), Color.argb(55, 255, 255, 255))
        })
        elevation = Ui.dp(c, Dim.FOCUS)
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
    }
    override fun onDraw(canvas: Canvas) {
        glyph.draw(canvas, width / 2f, height / 2f, width * .76f, ink)
    }
}

internal class SectionEntry(c: Context, private val section: Section, open: () -> Unit) : KitLine(c) {
    private val col = Ui.colors(c)
    private val name = label(c, Type.SECTION, 500)
    private val highlight = InsetDrawable(rounded(SidebarColors(col).selected), 0, px(Dim.SIDE_INSET), 0, px(Dim.SIDE_INSET))

    init {
        val (icon, color) = when (section) {
            Section.PC, Section.GENERAL -> Icon.GEAR to Accent.GRAPHITE
            Section.LOOK -> Icon.SUN to Accent.PURPLE
            Section.DESK -> Icon.MONITOR to Accent.BLUE
            Section.SPEED -> Icon.GAUGE to Accent.ORANGE
            Section.IMAGE -> Icon.IMAGE to Accent.PINK
            Section.ENGINE -> Icon.LAYERS to Accent.TEAL
            Section.MEMORY -> Icon.MEMORY to Accent.GREEN
            Section.HARDWARE -> Icon.CPU to Accent.GRAPHITE
            Section.WINDOWS -> Icon.WINDOWS to Accent.BLUE
            Section.INPUT -> Icon.GAMEPAD to Accent.PURPLE
            Section.DISKS -> Icon.DISK to Accent.TEAL
            Section.ADVANCED -> Icon.WRENCH to Accent.GRAPHITE
        }
        interactive(section.label.text(), Dim.SIDE_INSET)
        setPadding(px(Dim.GAP), 0, px(Dim.SPACE), 0)
        addView(Badge(c, icon, color), px(Dim.SIDE_ICON), px(Dim.SIDE_ICON))
        name.text = section.label.text()
        name.setPadding(px(Dim.GAP), 0, 0, 0)
        name.maxLines = 1
        name.setAutoSizeTextTypeUniformWithConfiguration(px(10), px(SettingsLayout.LABEL_SIZE), 1, android.util.TypedValue.COMPLEX_UNIT_PX)
        addView(name, LayoutParams(0, MATCH, 1f))
        name.gravity = Gravity.CENTER_VERTICAL
        setOnClickListener { open() }
    }

    fun select(active: Section) {
        isSelected = active == section
        setSurface(if (isSelected) highlight else null)
        name.setTextColor(if (isSelected) col.onAccent else col.text)
    }
}

internal class EngineIntro(c: Context) : KitLine(c) {
    private val col = Ui.colors(c)
    private val state = label(c, Type.NOTE, 600)
    init {
        minimumHeight = px(SettingsLayout.INTRO)
        val pad = px(Dim.ROW_PAD)
        setPadding(pad, px(Dim.SPACE), pad, px(Dim.SPACE))
        setSurface(GradientDrawable(GradientDrawable.Orientation.TL_BR, intArrayOf(
            blend(col.group, Accent.TEAL.dark, .18f), blend(col.group, Accent.BLUE.dark, .07f), col.group
        )).apply {
            cornerRadius = Ui.dp(c, Dim.GROUP_R)
            setStroke(maxOf(1, px(Dim.HAIRLINE)), col.line)
        })
        addView(Badge(c, Icon.LAYERS, Accent.TEAL), px(Dim.SIDE_ROW), px(Dim.SIDE_ROW))
        val copy = LinearLayout(c).apply {
            orientation = VERTICAL
            setPadding(pad, 0, px(Dim.SPACE), 0)
            addView(label(c, Type.HEAD, 600).apply { text = Section.ENGINE.label.text() })
            addView(label(c, Type.NOTE, 400, col.text2).apply { text = engineSummary.text() })
        }
        addView(copy, LayoutParams(0, WRAP, 1f))
        state.setPadding(px(Dim.GAP), px(Dim.SPACE), px(Dim.GAP), px(Dim.SPACE))
        state.accessibilityLiveRegion = ACCESSIBILITY_LIVE_REGION_POLITE
        addView(state, WRAP, WRAP)
    }
    fun update(count: Int) {
        val enabled = count > 0
        state.text = if (enabled) t("$count mục đang bật", "$count on") else t("Đã tắt", "Off")
        state.setTextColor(if (enabled) col.onAccent else col.text2)
        state.setSurface(rounded(if (enabled) SidebarColors(col).plate(Accent.TEAL.light, 4.6) else col.fill, Dim.MENU_R))
    }
}

internal fun LinearLayout.settingsGroup(heading: String): LinearLayout {
    val c = context
    val gap = if (childCount > 0) px(Dim.ROW_PAD) else 0
    if (heading.isNotBlank()) {
        addView(label(c, Type.SECTION, 600, Ui.colors(c).text2).apply {
            text = heading
            isAccessibilityHeading = true
            setPadding(px(Dim.ROW_PAD), 0, 0, px(Dim.SPACE))
            minimumHeight = px(SettingsLayout.HEADING)
        }, LinearLayout.LayoutParams(MATCH, WRAP).apply { topMargin = gap })
    }
    val box = LinearLayout(c).apply {
        orientation = LinearLayout.VERTICAL
        setSurface(rounded(Ui.colors(c).group, Dim.GROUP_R))
        clipToOutline = true
    }
    addView(box, LinearLayout.LayoutParams(MATCH, WRAP).apply { if (heading.isBlank()) topMargin = gap })
    return box
}

internal fun LinearLayout.addSetting(view: View) {
    if (childCount > 0) addView(divider(context), LinearLayout.LayoutParams(MATCH, maxOf(1, px(Dim.HAIRLINE))).apply {
        marginStart = px(Dim.ROW_PAD)
        marginEnd = marginStart
    })
    addView(view, MATCH, WRAP)
}

internal class SettingLine(c: Context, val title: String, private val show: (String, String) -> Unit,
                           featureId: String? = null) : KitLine(c) {
    private val detail = label(c, Type.NOTE, 400, Ui.colors(c).text2)
    private val more = IconButton(c, Icon.INFO, t("Chi tiết", "Details") + " · " + title)
    var note = ""
        set(value) {
            field = value
            detail.text = value.substringBefore('\n')
            detail.visibility = if (value.isBlank()) GONE else VISIBLE
        }
    var info: (() -> Unit)? = null
    var onClick: (() -> Unit)? = null
        set(value) {
            field = value
            interactive(title)
            setOnClickListener { onClick?.invoke() }
        }
    var control: View? = null
        set(value) {
            field?.let { removeView(it) }
            field = value
            if (value != null) addView(value, WRAP, WRAP)
        }

    init {
        val feature = featureId != null
        minimumHeight = px(if (feature) SettingsLayout.FEATURE.toFloat() else Dim.ROW)
        setPadding(px(Dim.ROW_PAD), 0, px(Dim.ROW_PAD), 0)
        if (feature) {
            val (icon, color) = when (featureId) {
                "engine" -> Icon.LAYERS to Accent.TEAL
                "opt.hinh.optics" -> Icon.EYE to Accent.BLUE
                "opt.hinh.tile" -> Icon.GRID to Accent.GRAPHITE
                "opt.hinh.net" -> Icon.SPARKLE to Accent.PURPLE
                "opt.hinh.fluid" -> Icon.FRAMES to Accent.TEAL
                "opt.hinh.flow" -> Icon.BOLT to Accent.ORANGE
                else -> Icon.GPU to Accent.GREEN
            }
            addView(Badge(c, icon, color), LayoutParams(px(Dim.SIDE_ICON), px(Dim.SIDE_ICON)).apply {
                marginEnd = px(Dim.GAP)
            })
        }
        val copy = LinearLayout(c).apply {
            orientation = VERTICAL
            setPadding(0, px(Dim.STROKE), px(Dim.GAP), px(Dim.STROKE))
            addView(label(c, Type.BODY, if (feature) 600 else 500).apply { text = title }, MATCH, WRAP)
            detail.maxLines = 1
            detail.ellipsize = TextUtils.TruncateAt.END
            addView(detail, MATCH, WRAP)
        }
        addView(copy, LayoutParams(0, WRAP, 1f))
        more.setOnClickListener { info?.invoke() ?: show(title, note) }
        more.visibility = GONE
        addView(more, WRAP, WRAP)
    }

    // Tính cả khoảng nút chi tiết đang chiếm khi cửa sổ đổi cỡ.
    override fun onMeasure(w: Int, h: Int) {
        super.onMeasure(w, h)
        val room = detail.measuredWidth + if (more.visibility == VISIBLE) more.measuredWidth else 0
        val needed = info != null || '\n' in note || note.isNotBlank() && detail.paint.measureText(note) > room
        if (needed != (more.visibility == VISIBLE)) {
            more.visibility = if (needed) VISIBLE else GONE
            super.onMeasure(w, h)
        }
    }
}
