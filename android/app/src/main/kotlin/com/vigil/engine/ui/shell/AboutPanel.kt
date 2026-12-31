package com.vigil.engine.ui.shell

import android.app.ActivityManager
import android.content.pm.PackageManager
import android.os.Build
import android.os.StatFs
import android.text.format.Formatter
import android.view.Gravity
import android.view.View
import android.widget.ImageView
import android.widget.LinearLayout
import com.vigil.engine.DesktopActivity
import com.vigil.engine.Engine
import com.vigil.engine.GlassDialog
import com.vigil.engine.Look.t
import com.vigil.engine.R
import com.vigil.engine.Store
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui

internal fun known(value: String?) = value?.trim()?.takeUnless {
    it.isBlank() || it.equals("unknown", true) || it.equals("null", true) || it.equals("n/a", true)
}

internal fun modelName(make: String?, model: String?): String? {
    val name = known(model) ?: return null
    val brand = known(make) ?: return name
    return if (name.startsWith(brand, true)) name else "$brand $name"
}

internal fun vulkanName(version: Int?): String? {
    if (version == null || version shr 22 <= 0) return null
    return "Vulkan ${version shr 22}.${(version shr 12) and 1023}"
}

@Suppress("DEPRECATION")
internal fun AppRegistry.showAboutPanel() {
    val pm = a.packageManager
    val pkg = runCatching { pm.getPackageInfo(a.packageName, 0) }.getOrNull()
    val version = known(pkg?.versionName)
    val col = Ui.colors(a)
    val gap = Ui.px(a, Dim.GAP)
    val space = Ui.px(a, Dim.SPACE)
    val brand = LinearLayout(a).apply {
        orientation = LinearLayout.VERTICAL
        gravity = Gravity.CENTER_HORIZONTAL
        val size = Ui.px(a, 2 * Dim.HIT)
        addView(ImageView(a).apply {
            setImageResource(R.drawable.ic_vigil)
            importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
        }, size, size)
        addView(label(a, Type.TITLE, 600).apply {
            text = "Vigil PC"
            gravity = Gravity.CENTER
            isAccessibilityHeading = true
            setPadding(0, gap, 0, 0)
        })
        version?.let {
            addView(label(a, Type.SECTION, 400, col.text2).apply {
                text = t("Phiên bản $it", "Version $it")
                gravity = Gravity.CENTER
            })
        }
    }
    val table = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }
    fun row(key: String, read: () -> String?) {
        val value = known(runCatching(read).getOrNull()) ?: return
        val line = KitLine(a).apply {
            gravity = Gravity.TOP
            setPadding(0, space, 0, space)
            addView(label(a, Type.SECTION, 500, col.text2).apply {
                text = key
                gravity = Gravity.END
            }, LinearLayout.LayoutParams(0, WRAP, .4f))
            addView(label(a, Type.SECTION, 500).apply {
                text = value
            }, LinearLayout.LayoutParams(0, WRAP, .6f).apply { marginStart = gap })
        }
        table.addView(line, MATCH, WRAP)
    }
    row(t("Máy", "Model")) { modelName(Build.MANUFACTURER, Build.MODEL) }
    row("Chip") {
        if (Build.VERSION.SDK_INT >= 31) modelName(Build.SOC_MANUFACTURER, Build.SOC_MODEL)
        else known(Build.HARDWARE)
    }
    row(t("Bộ nhớ", "Memory")) {
        val info = ActivityManager.MemoryInfo()
        a.getSystemService(ActivityManager::class.java).getMemoryInfo(info)
        info.totalMem.takeIf { it > 0 }?.let { Formatter.formatFileSize(a, it) }
    }
    row(t("Đồ họa", "Graphics")) {
        known(runCatching { Engine.gpuModel() }.getOrNull()) ?: vulkanName(
            pm.systemAvailableFeatures.firstOrNull { it.name == PackageManager.FEATURE_VULKAN_HARDWARE_VERSION }?.version
        )
    }
    row(t("Màn hình", "Display")) {
        val mode = a.windowManager.defaultDisplay.mode
        val w = mode.physicalWidth
        val h = mode.physicalHeight
        if (w > 0 && h > 0) "${maxOf(w, h)} × ${minOf(w, h)}" else null
    }
    row("Android") { Build.VERSION.RELEASE }
    row(t("Ổ C còn trống", "Drive C free")) {
        Formatter.formatFileSize(a, StatFs(Store.root(a).path).availableBytes)
    }
    // Engine được đóng cùng APK. Dùng phiên bản như DeviceReport và thêm số bản dựng.
    row("Vigil Engine") { version?.let { "$it (${pkg?.longVersionCode})" } }

    val narrow = a.resources.configuration.run { screenWidthDp < Dim.HIT * 9 || fontScale > 1.2f }
    val content = KitLine(a).apply {
        accessibilityPaneTitle = t("Giới thiệu về máy", "About this PC")
        if (narrow) {
            orientation = LinearLayout.VERTICAL
            addView(brand, MATCH, WRAP)
            addView(table, LinearLayout.LayoutParams(MATCH, WRAP).apply { topMargin = gap })
        } else {
            addView(brand, Ui.px(a, Dim.HIT * 2.75f), WRAP)
            addView(table, LinearLayout.LayoutParams(0, WRAP, 1f).apply { marginStart = gap })
        }
    }
    GlassDialog(a).setPanel(content)
        .setNegativeButton(t("Đóng", "Close"), null)
        .setPositiveButton(t("Thông tin thêm…", "More Info…")) { _, _ -> open("settings") }
        .show()
}
