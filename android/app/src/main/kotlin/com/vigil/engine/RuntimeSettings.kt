package com.vigil.engine

import android.app.Activity
import android.content.res.ColorStateList
import android.graphics.Typeface
import android.view.Gravity
import android.view.View
import android.widget.LinearLayout
import android.widget.RadioButton
import android.widget.RadioGroup
import android.widget.Switch
import android.widget.TextView
import android.widget.Toast
import java.io.File
import java.io.IOException

/** Only the settings sheet reads preferences. Launch resolves the selected profile separately. */
internal class RuntimeSettings(private val list: LinearLayout, private val game: File?) {
    private val c = list.context
    private fun dp(px: Int) = (px * c.resources.displayMetrics.density + .5f).toInt()
    private fun t(vi: String, en: String) = Look.t(vi, en)
    private fun label(value: String, heading: Boolean = false) = TextView(c).apply {
        text = value
        textSize = if (heading) 15f else 13f
        setTextColor(if (heading) Look.TEXT else Look.DIM)
        if (heading) typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL)
        setPadding(dp(4), dp(8), dp(4), dp(8))
    }

    private fun resolution(exe: File) {
        val activity = c as? Activity ?: return
        val profile = GameResolution(c.filesDir, exe)
        val title = t("Độ phân giải gốc", "Base resolution")
        val choices = listOf(t("Theo máy PC", "Use PC settings")) + Store.SIZES.map { it.substringAfter('x') + "p" }
        var current = Store.SIZES.indexOf(profile.read()) + 1
        fun caption() = "$title  ·  ${choices[current]}  ›"
        list.addView(label(caption(), true).apply {
            minHeight = dp(48)
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(14), dp(8), dp(14), dp(8))
            setTextColor(Look.TEAL)
            background = Look.press(dp(12).toFloat(), Look.round(0x14FFFFFF, dp(12).toFloat()))
            setOnClickListener {
                GlassDialog(activity).setTitle(title).setSingleChoiceItems(choices.toTypedArray(), current) { dialog, index ->
                    dialog.dismiss()
                    if (index != current) try {
                        profile.save(Store.SIZES.getOrNull(index - 1))
                        current = index
                        text = caption()
                    } catch (e: IOException) {
                        Toast.makeText(c, e.userText(), Toast.LENGTH_LONG).show()
                    }
                }.show()
            }
        }, LinearLayout.LayoutParams(-1, -2))
        list.addView(label(t("Chỉ áp dụng khi mở game toàn màn hình. Khung hình và Vigil Optics vẫn theo máy PC.",
            "Only applies when opening this game in full screen. Picture shape and Vigil Optics still follow the PC settings.")))
    }

    fun show() {
        val names = linkedMapOf(
            "auto" to t("Tự động", "Auto"),
            "full" to "Full Driver",
            "standard" to t("Tiêu chuẩn", "Standard"),
            "custom" to t("Tùy chỉnh", "Custom")
        )
        val options = linkedMapOf<String, String>()
        if (game != null) {
            val pc = names[RuntimeProfiles.mode(c, null)] ?: names.getValue("auto")
            options["inherit"] = t("Theo máy PC", "Use PC settings") + " · " + pc
        }
        options.putAll(names)
        var mode = RuntimeProfiles.mode(c, game).takeIf { it in options } ?: options.keys.first()
        var mask = RuntimeProfiles.mask(c, game)
        list.addView(label(if (game == null) t("Trình điều khiển mặc định", "Default driver mode")
            else t("Trình điều khiển cho game này", "Driver mode for this game"), true))
        val group = RadioGroup(c).apply {
            orientation = RadioGroup.VERTICAL
            background = Look.round(0x14FFFFFF, dp(16).toFloat())
            setPadding(dp(4), dp(4), dp(4), dp(4))
        }
        val note = label("")
        val advanced = LinearLayout(c).apply { orientation = LinearLayout.VERTICAL }
        var expanded = RuntimeProfiles.isAdvanced(mode)
        val disclosure = label("", true).apply {
            minHeight = dp(48)
            gravity = Gravity.CENTER_VERTICAL
            background = Look.press(dp(12).toFloat(), null)
            setTextColor(Look.TEAL)
        }
        val buttons = options.mapValues { (key, title) ->
            RadioButton(c).apply {
                id = View.generateViewId()
                text = title
                textSize = 14f
                minHeight = dp(48)
                gravity = Gravity.CENTER_VERTICAL
                buttonTintList = ColorStateList.valueOf(Look.TEAL)
                group.addView(this, RadioGroup.LayoutParams(-1, -2))
                isChecked = mode == key
            }
        }
        // Keep one RadioGroup so selection remains exclusive across the fold.
        group.addView(disclosure, buttons.keys.indexOf("standard"))
        fun refresh() {
            val active = if (!expanded && RuntimeProfiles.isAdvanced(mode)) " · " + names.getValue(mode) else ""
            disclosure.text = (if (expanded)  "▾  " else "▸  ") + t("Nâng cao", "Advanced") + active
            disclosure.contentDescription = disclosure.text.toString() +
                if (expanded) t(", thu gọn", ", collapse") else t(", mở rộng", ", expand")
            buttons.forEach { (key, button) ->
                button.visibility = if (expanded || !RuntimeProfiles.isAdvanced(key)) View.VISIBLE else View.GONE
                button.setTextColor(if (key == mode) Look.TEAL else Look.TEXT)
                button.background = Look.press(dp(12).toFloat(),
                    if (key == mode) Look.round(0x202FD5BC, dp(12).toFloat()) else null)
            }
            note.text = when (mode) {
                "inherit" -> t("Game dùng chế độ trình điều khiển của máy PC.", "This game uses the PC driver mode.")
                "standard" -> t("Tắt các thành phần nâng cao để giảm tải.", "Leave advanced components off to reduce overhead.")
                "full" -> t("Bật dịch vụ Windows, driver phần mềm, HID và chia sẻ giữa các tiến trình. Một số driver nhân chưa được hỗ trợ.",
                    "Enable Windows services, software drivers, HID and process sharing. Some kernel drivers remain unsupported.")
                "custom" -> t("Chọn các thành phần cần dùng.", "Select the components to enable.")
                else -> t("Vigil tự chọn HID và chế độ chia sẻ theo thư viện game cần dùng.", "Vigil selects HID and sharing based on required libraries.")
            }
            advanced.visibility = if (expanded && mode == "custom") View.VISIBLE else View.GONE
        }
        disclosure.setOnClickListener {
            expanded = !expanded
            refresh()
        }
        group.setOnCheckedChangeListener { _, id ->
            val next = buttons.entries.firstOrNull { it.value.id == id }?.key ?: return@setOnCheckedChangeListener
            if (mode != next) {
                mode = next
                expanded = RuntimeProfiles.isAdvanced(mode)
                RuntimeProfiles.save(c, game, mode, mask)
                refresh()
            }
        }
        for ((bit, title) in listOf(
            1 to t("Driver phần mềm", "Software driver host"),
            2 to t("Dịch vụ Windows", "Windows services"),
            4 to t("HID nâng cao · Thử nghiệm", "Advanced HID · Experimental"),
            8 to t("Màn hình chung", "Shared desktop"),
            16 to t("Sự kiện liên tiến trình", "Shared events")
        )) {
            advanced.addView(Switch(c).apply {
                text = title
                textSize = 14f
                setTextColor(Look.TEXT)
                minHeight = dp(48)
                switchPadding = dp(12)
                isChecked = (mask and bit) != 0
                setOnCheckedChangeListener { _, checked ->
                    mask = if (checked) mask or bit else mask and bit.inv()
                    RuntimeProfiles.save(c, game, "custom", mask)
                }
            }, LinearLayout.LayoutParams(-1, -2))
        }
        refresh()
        list.addView(label(t("Direct3D và Vulkan dùng chung cho mọi chế độ, tùy khả năng GPU.",
            "All modes use the same Direct3D and Vulkan runtime, subject to GPU support.")))
        list.addView(group)
        list.addView(note)
        list.addView(advanced)
        game?.let { exe ->
            resolution(exe)
            val scan = RuntimeProfiles.last(c, exe)
            if (scan != null && scan.optInt("drivers") > 0) {
                val count = scan.optInt("drivers")
                list.addView(label(t("C\u00f3 $count t\u1ec7p .sys. Ch\u01b0a x\u00e1c nh\u1eadn game c\u1ea7n driver.", "$count .sys files found. Driver requirement unconfirmed.")))
            }
            val status = when (scan?.optString("state")) {
                "unsupported" -> t("Chưa hỗ trợ kiến trúc", "Unsupported architecture")
                "missing" -> t("Thiếu hoặc không tương thích", "Missing or incompatible")
                "partial" -> t("Cần kiểm tra thêm", "Partially verified")
                "scanned" -> t("Đã quét các DLL bắt buộc", "Required DLL scan complete")
                else -> t("Chưa xác minh", "Unverified")
            }
            list.addView(label(t("Lần kiểm tra gần nhất", "Last scan"), true))
            list.addView(label(listOf(status, scan?.optString("arch").orEmpty(),
                scan?.optString("missing").orEmpty()).filter { it.isNotEmpty() }.joinToString(" · ")))
        }
        list.addView(label(t("Tự lưu và áp dụng khi mở lại game.", "Saved automatically. Applies on the next launch.")))
    }
}
