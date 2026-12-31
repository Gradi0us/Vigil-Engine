package com.vigil.engine.ui.shell

import android.graphics.Canvas
import android.graphics.Paint
import android.media.AudioManager
import android.provider.Settings
import android.view.Gravity
import android.view.View
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.LinearLayout.LayoutParams as Line
import com.vigil.engine.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.glass.GlassPane
import com.vigil.engine.ui.glass.GlassStyle
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.*
import kotlin.math.roundToInt

internal class ControlCenter(private val a: DesktopActivity, private val apps: AppRegistry) {
    private val root get() = apps.root
    private var layer: FrameLayout? = null
    private var motion: Motion? = null
    private var closing = false
    val visible get() = layer != null
    private val prefs = Store.prefs(a)

    private fun FrameLayout.LayoutParams.place(safe: SafeArea) = apply {
        setMargins(safe.windowLeft, safe.windowTop, safe.windowRight, safe.windowBottom)
    }
    private fun placement() = FrameLayout.LayoutParams(WRAP, WRAP, Gravity.TOP or Gravity.RIGHT).place(apps.safe)

    fun insets(safe: SafeArea) {
        val panel = layer?.getChildAt(0) ?: return
        panel.layoutParams = (panel.layoutParams as FrameLayout.LayoutParams).place(safe)
    }
    fun toggle(button: View) {
        if (visible) { dismiss(); return }
        val shield = FrameLayout(a)
        closing = false
        layer = shield
        shield.clipChildren = false
        shield.clipToPadding = false
        apps.track(shield)
        val audio = a.getSystemService(AudioManager::class.java)
        val stream = AudioManager.STREAM_MUSIC
        val maximum = audio.getStreamMaxVolume(stream)
        val volume = !audio.isVolumeFixed && maximum > 0
        val place = placement()
        val size = ControlLayout(root.resources.displayMetrics.density,
            root.height - place.topMargin - place.bottomMargin, volume)
        place.width = minOf(size.width, root.width - place.leftMargin - place.rightMargin)
        place.height = size.height
        val panel = GlassPane(a, GlassStyle.PANEL, apps.behind).apply { isClickable = true }
        val palette = Ui.colors(a)
        val colors = ControlColors(palette)
        val gap = size.gap
        val body = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL
            background = rounded(colors.veil, panel.glass.radius)
            setPadding(gap, 0, gap, gap)
        }
        fun pair(left: View, right: View, space: Int = 0) {
            val row = KitLine(a)
            row.addView(left, Line(0, MATCH, 1f))
            row.addView(right, Line(0, MATCH, 1f).apply { leftMargin = gap })
            body.addView(row, Line(MATCH, size.row).apply { topMargin = space })
        }
        fun tile(icon: Icon, name: String, initial: Boolean, change: (Boolean) -> Unit) =
            ControlTile(a, colors, icon, name, initial, change)

        body.addView(label(a, Type.HEAD, 600).apply {
            text = t("Trung tâm điều khiển", "Control Center")
            isAccessibilityHeading = true
            gravity = Gravity.CENTER_VERTICAL
            setPadding(gap, 0, gap, 0)
        }, MATCH, size.heading)
        val metric = Store.metricMode(a)
        pair(
            tile(Icon.GAUGE, t("Hiệu năng cao", "High performance"), Store.fast(a)) { Store.setFast(a, it) },
            tile(Icon.MONITOR, "Vigil Metric · HUD", metric != 0) {
                prefs.edit().putInt("metric", hudMode(it, metric)).apply()
            }
        )
        val pad = prefs.getInt("pad", 0)
        pair(
            tile(Icon.IMAGE, "FluidMotion", Store.fluid(a) == 2) { Store.setFluid(a, if (it) 2 else 0) },
            tile(Icon.GAMEPAD, t("Tay cầm ảo", "Virtual gamepad"), pad == 1) {
                prefs.edit().putInt("pad", padMode(it, pad)).apply()
            }, gap
        )
        body.addView(label(a, Type.NOTE, 500).apply {
            text = t("Áp dụng từ lần mở game sau", "Applies on next game launch")
            gravity = Gravity.CENTER_VERTICAL
            setPadding(gap, 0, gap, 0)
        }, MATCH, size.note)
        pair(
            tile(Icon.MOON, t("Chế độ tối", "Dark mode"), palette.dark) {
                prefs.edit().putString(Ui.MODE, if (it) "dark" else "light").apply()
                dismiss()
            },
            ControlTile(a, colors, Icon.GEAR, t("Cài đặt", "Settings"), null) {
                dismiss()
                apps.open("settings")
            }
        )
        val levels = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL
            background = controlSurface(colors)
        }
        fun slider(icon: Icon, name: String, initial: Float, count: Int = 0, change: (Float) -> Unit) {
            val line = KitLine(a)
            line.setPadding(gap, 0, gap, 0)
            val number = label(a, Type.SECTION, 500).apply {
                gravity = Gravity.END or Gravity.CENTER_VERTICAL
                importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
            }
            fun read(v: Float) { number.text = "${(100 * v).roundToInt()}%" }
            read(initial)
            line.addView(Emblem(a, icon).apply { tint = palette.text }, line.px(Dim.CONTROL), MATCH)
            line.addView(ControlTrack(a, count, initial) {
                read(it)
                change(it)
            }.apply { contentDescription = name }, Line(0, MATCH, 1f))
            line.addView(number, line.px(Dim.ROW), MATCH)
            levels.addView(line, MATCH, size.slider)
        }
        if (volume) {
            slider(Icon.SPEAKER, t("Âm lượng đa phương tiện", "Media volume"),
                audio.getStreamVolume(stream).toFloat() / maximum, maximum) {
                try { audio.setStreamVolume(stream, (it * maximum).roundToInt(), 0) }
                catch (e: SecurityException) { a.toast(e.userText()) }
            }
        }
        val level = a.window.attributes.screenBrightness
        val current = if (level >= 0) level else
            Settings.System.getInt(a.contentResolver, Settings.System.SCREEN_BRIGHTNESS, 128) / 255f
        slider(Icon.SUN, t("Độ sáng cửa sổ", "Window brightness"), current.coerceIn(0f, 1f)) { v ->
            a.window.attributes = a.window.attributes.apply { screenBrightness = v }
        }
        body.addView(levels, Line(MATCH, WRAP).apply { topMargin = gap })
        panel.addView(body, MATCH, MATCH)
        shield.addView(panel, place)
        shield.isFocusableInTouchMode = true
        shield.contentDescription = t("Đóng", "Close")
        shield.setOnClickListener { dismiss() }
        val calm = Ui.calm(a)
        val spring = Motion(panel, Springs.SHEET) {
            panel.alpha = it.coerceIn(0f, 1f)
            if (!calm) { panel.scaleX = .65f + .35f * it; panel.scaleY = panel.scaleX }
        }.apply { opacityOnly = true }
        motion = spring
        spring.snap(0f)
        panel.addOnLayoutChangeListener { v, _, _, _, _, _, _, _, _ ->
            v.pivotX = v.width.toFloat()
            v.pivotY = 0f
        }
        root.addView(shield, MATCH, MATCH)
        shield.requestFocus()
        panel.accessibilityPaneTitle = button.contentDescription
        spring.to(1f)
    }

    fun dismiss() {
        val current = layer ?: return
        if (closing) return
        closing = true
        motion?.to(0f) { root.removeView(current); layer = null; motion = null }
    }
}

private fun View.controlSurface(colors: ControlColors) = rounded(colors.tile, Dim.GROUP_R).apply {
    setStroke(maxOf(1, px(Dim.HAIRLINE)), Ui.colors(context).line)
}

private class ControlTile(
    a: DesktopActivity, colors: ControlColors, icon: Icon, name: String,
    initial: Boolean?, change: (Boolean) -> Unit
) : KitLine(a) {
    init {
        val col = Ui.colors(a)
        val gap = px(Dim.GAP)
        val side = px(Dim.CONTROL)
        val symbol = Emblem(a, icon)
        background = controlSurface(colors)
        setPadding(gap, 0, gap, 0)
        interactive(name)
        clipToOutline = true
        addView(symbol, side, side)
        val captions = LinearLayout(a).apply {
            orientation = VERTICAL
            importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS
        }
        fun caption(size: Float, weight: Int, color: Int) = label(a, size, weight, color).apply {
            setSingleLine()
            setHorizontallyScrolling(false)
            setAutoSizeTextTypeUniformWithConfiguration(px(Type.NOTE - 1), px(size), 1, android.util.TypedValue.COMPLEX_UNIT_PX)
            captions.addView(this, MATCH, px(size + Dim.SPACE))
        }
        caption(Type.SECTION, 600, col.text).text = name
        addView(captions, Line(0, WRAP, 1f).apply { leftMargin = gap })
        fun circle(active: Boolean) {
            symbol.background = rounded(if (active) col.accent else col.select, Dim.CONTROL / 2)
            symbol.tint = if (active) col.onAccent else col.text
        }
        if (initial == null) {
            circle(false)
            addView(Emblem(a, Icon.CHEVRON_RIGHT).apply { tint = colors.detail }, px(Dim.GLYPH), MATCH)
            setOnClickListener { change(true) }
        } else {
            accessibilityDelegate = object : View.AccessibilityDelegate() {
                override fun onInitializeAccessibilityNodeInfo(host: View, info: AccessibilityNodeInfo) {
                    super.onInitializeAccessibilityNodeInfo(host, info)
                    info.className = android.widget.Switch::class.java.name
                    info.isCheckable = true
                    info.isChecked = host.isActivated
                }
            }
            val status = caption(Type.NOTE, 500, colors.detail)
            fun update(enabled: Boolean) {
                isActivated = enabled
                circle(enabled)
                status.text = if (enabled) t("Bật", "On") else t("Tắt", "Off")
            }
            update(initial)
            setOnClickListener {
                update(!isActivated)
                change(isActivated)
            }
        }
    }
}

/** Mở rộng nền rãnh, giữ núm kính, kéo, hủy, phím và trợ năng của Track. */
private class ControlTrack(
    a: DesktopActivity, steps: Int, initial: Float, private val change: (Float) -> Unit
) : Track(a, false) {
    private val col = Ui.colors(a)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val radius = Ui.dp(a, Dim.GAP)
    private val inset = Ui.dp(a, Dim.SLIDER_END)
    init {
        divisions = steps
        assign(initial)
        setWillNotDraw(false)
    }
    override fun changed(v: Float) {
        invalidate()
        change(v)
    }
    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val y = height / 2f
        val x = inset + (width - 2 * inset) * amount
        paint.color = col.fill
        canvas.drawRoundRect(inset - radius, y - radius, width - inset + radius, y + radius, radius, radius, paint)
        paint.color = col.accent
        canvas.drawRoundRect(inset - radius, y - radius, x + radius, y + radius, radius, radius, paint)
    }
}
