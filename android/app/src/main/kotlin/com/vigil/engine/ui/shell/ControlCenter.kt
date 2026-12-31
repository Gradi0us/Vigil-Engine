package com.vigil.engine.ui.shell

import com.vigil.engine.*
import android.view.Gravity
import android.view.View
import android.widget.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.glass.*
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.*
import android.media.AudioManager
import android.provider.Settings
import android.widget.LinearLayout.LayoutParams as Line
import kotlin.math.roundToInt

internal class ControlCenter(private val a: DesktopActivity, private val apps: AppRegistry) {
    private val root get() = apps.root
    private var layer: FrameLayout? = null
    private var motion: Motion? = null
    private var closing = false
    val visible get() = layer != null
    private val prefs = Store.prefs(a)
    fun insets(safe: SafeArea) {
        val shield = layer ?: return
        shield.setPadding(safe.windowLeft, safe.windowTop, safe.windowRight, safe.windowBottom)
    }
    fun toggle(button: View) {
        if (visible) { dismiss(); return }
        val shield = object : FrameLayout(a) {
            override fun onMeasure(w: Int, h: Int) {
                getChildAt(0)?.layoutParams?.width =
                    minOf(Ui.px(a, 268), (MeasureSpec.getSize(w) - paddingLeft - paddingRight).coerceAtLeast(1))
                super.onMeasure(w, h)
            }
        }
        closing = false
        layer = shield
        insets(apps.safe)
        shield.clipChildren = false
        shield.clipToPadding = false
        apps.track(shield)
        val panel = GlassPane(a, GlassStyle.PANEL, apps.behind)
        panel.isClickable = true
        val gap = panel.px(Dim.ROW_PAD)
        val body = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(gap, gap, gap, gap)
        }
        fun row(icon: Icon, name: String, control: View, value: View? = null) {
            val line = KitLine(a)
            line.addView(Emblem(a, icon), line.px(24), line.px(24))
            control.contentDescription = name
            if (value == null) {
                line.addView(label(a).apply { text = name; setPadding(gap, 0, 0, 0) }, Line(0, -2, 1f))
                line.addView(control)
            } else {
                line.addView(control, Line(0, -2, 1f))
                line.addView(value, line.px(42), -2)
            }
            body.addView(line, -1, -2)
            body.addView(View(a).apply { setBackgroundColor(Ui.colors(a).line) }, -1, maxOf(1, line.px(.5f)))
        }
        fun toggle(icon: Icon, name: String, current: Boolean, change: (Boolean) -> Unit) {
            row(icon, name, Toggle(a).apply { checked = current; onChange = change })
        }
        fun slider(icon: Icon, name: String, initial: Float, count: Int = 0, change: (Float) -> Unit) {
            val number = label(a, Type.NOTE, 500).apply { gravity = Gravity.END }
            fun read(v: Float) { number.text = "${(100*v).roundToInt()}%" }
            read(initial)
            row(icon, name, Slider(a).apply {
                steps = count
                value = initial
                onChange = { read(it); change(it) }
            }, number)
        }
        body.addView(label(a, Type.HEAD, 600).apply { text = t("Trung tâm điều khiển", "Control Center") })
        toggle(Icon.GAUGE, t("Hiệu năng cao", "High performance"), Store.fast(a)) { Store.setFast(a, it) }
        val metric = Store.metricMode(a)
        toggle(Icon.MONITOR, "Vigil Metric · HUD", metric != 0) {
            prefs.edit().putInt("metric", if (it) maxOf(1, metric) else 0).apply()
        }
        toggle(Icon.IMAGE, "FluidMotion", Store.fluid(a) == 2) { Store.setFluid(a, if (it) 2 else 0) }
        val pad = prefs.getInt("pad", 0)
        toggle(Icon.GAMEPAD, t("Tay cầm ảo", "Virtual gamepad"), pad == 1) {
            prefs.edit().putInt("pad", if (it) 1 else if (pad == 2) 2 else 0).apply()
        }
        body.addView(label(a, Type.NOTE, 400, Ui.colors(a).text2).apply {
            text = t("Áp dụng khi mở game tiếp theo", "Applies to the next game launch")
        })
        val audio = a.getSystemService(AudioManager::class.java)
        val stream = AudioManager.STREAM_MUSIC
        val maximum = audio.getStreamMaxVolume(stream)
        if (!audio.isVolumeFixed && maximum > 0) {
            slider(Icon.SPEAKER, t("Âm lượng đa phương tiện", "Media volume"),
                audio.getStreamVolume(stream).toFloat()/maximum, maximum) {
                try { audio.setStreamVolume(stream, (it*maximum).roundToInt(), 0) }
                catch (e: SecurityException) { a.toast(e.userText()) }
            }
        }
        val level = a.window.attributes.screenBrightness
        val current = if (level >= 0) level else Settings.System.getInt(a.contentResolver, Settings.System.SCREEN_BRIGHTNESS, 128)/255f
        slider(Icon.SUN, t("Độ sáng cửa sổ", "Window brightness"), current.coerceIn(0f, 1f)) { v ->
            a.window.attributes = a.window.attributes.apply { screenBrightness = v }
        }
        toggle(Icon.MOON, t("Giao diện tối", "Dark mode"), Ui.dark(a)) {
            prefs.edit().putString(Ui.MODE, if (it) "dark" else "light").apply()
            dismiss()
        }
        body.addView(PushButton(a, t("Cài đặt", "Settings")).apply {
            setOnClickListener { dismiss(); apps.open("settings") }
        })
        panel.addView(ScrollView(a).apply { addView(body, -1, -2) }, -1, -2)
        val origin = IntArray(2)
        button.getLocationInWindow(origin)
        val xy = IntArray(2)
        root.getLocationInWindow(xy)
        shield.addView(panel, FrameLayout.LayoutParams(-2, -2, Gravity.END))
        shield.isFocusableInTouchMode = true
        shield.contentDescription = t("Đóng", "Close")
        shield.setOnClickListener { dismiss() }
        root.addView(shield, -1, -1)
        shield.requestFocus()
        val calm = Ui.calm(a)
        val spring = Motion(panel, Springs.SHEET) {
            panel.alpha = it.coerceIn(0f, 1f)
            if (!calm) { panel.scaleX = .15f+.85f*it; panel.scaleY = panel.scaleX }
        }.apply { opacityOnly = true }
        motion = spring
        spring.snap(0f)
        panel.post {
            if (motion === spring && !closing) {
                panel.pivotX = origin[0] - xy[0] + button.width/2f - panel.left
                panel.pivotY = origin[1] - xy[1] + button.height/2f - panel.top
                spring.to(1f)
            }
        }
    }
    fun dismiss() {
        val current = layer ?: return
        if (closing) return
        closing = true
        motion?.to(0f) { root.removeView(current); layer = null; motion = null }
    }
}
