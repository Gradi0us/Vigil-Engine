package com.vigil.engine.ui.apps.settings

import android.content.ActivityNotFoundException
import android.content.Intent
import android.provider.Settings
import android.text.InputType
import android.widget.EditText
import android.widget.LinearLayout
import com.vigil.engine.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.*
import java.io.File

internal class SettingsActions(private val host: SettingsView) {
    private val c = host.context
    private val data = host.data
    private val scope = host.scope

    fun info(title: String, text: String) {
        Alert(c, title, text, t("Đóng", "Close")).show(host)
    }

    fun confirm(title: String, text: String, action: () -> Unit) {
        Alert(c, title, text).apply { onConfirm = action }.show(host)
    }

    fun restart() = confirm(t("Khởi động lại PC", "Restart PC"),
        t("Lưu công việc và đóng các chương trình trước khi khởi động lại.",
            "Save your work and close all programs before restarting."), scope.restart)

    fun perform(row: Setting) {
        val title = row.title.text()
        when (row.id) {
            "health" -> host.load({ health(c) }) { info(title, it) }
            "bluetooth" -> try {
                c.startActivity(Intent(Settings.ACTION_BLUETOOTH_SETTINGS))
            } catch (_: ActivityNotFoundException) {
                host.toast(t("Mở Bluetooth trong Cài đặt của máy", "Open Bluetooth in device settings"))
            }
            "report" -> host.load({ report(c) }, host::toast)
            "otg" -> host.redraw()
            "export", "import" -> scope.storage(row.id == "import")
            "previous" -> previous(title)
            "openDrive" -> {
                val drive = data.profile?.drive
                if (drive == null) host.toast(t("Hãy chọn lại PC", "Choose a PC again"))
                else host.load({ drive.root(c.filesDir) }, scope.openFiles)
            }
            "extra" -> edit(title, Store.extra(c), false) { text -> data.save(row, text); host.redraw() }
            "reset" -> confirm(title, t("Đặt lại phần cứng ảo, bộ nhớ, mức chạy và các tùy chọn engine?",
                "Reset virtual hardware, memory, performance and engine options?")) {
                host.change({ data.engine.reset() })
            }
            "clean" -> confirm(title, t("Đóng game trước. Chỉ xóa tệp .tmp hơn 7 ngày trong bộ nhớ đệm OTG riêng của Vigil.",
                "Close games first. Only .tmp files older than 7 days in Vigil’s own OTG cache will be removed.")) {
                host.change({ temporary(c, true) })
            }
        }
    }

    private fun previous(title: String) {
        val choices = GameDrive.SLOTS.map { GameDrive(it) }
        val selector = PopButton(c, choices.map { it.title() })
        selector.contentDescription = t("Chọn PC", "Choose PC")
        Sheet(c, title, selector, t("Mở", "Open")).apply {
            onConfirm = {
                val drive = choices[selector.index]
                host.load({
                    val directory = drive.userFolder(c.filesDir, "Documents").parentFile
                    if (directory == null || !directory.isDirectory)
                        throw UserFailure(t("PC chưa có dữ liệu", "This PC has no data yet"))
                    directory
                }, scope.openFiles)
            }
        }.show(host)
    }

    private fun edit(title: String, value: String, numeric: Boolean, done: (String) -> Unit) {
        val input = EditText(c).apply {
            Ui.style(this)
            contentDescription = title
            if (numeric) inputType = InputType.TYPE_CLASS_NUMBER
            setText(value)
            selectAll()
            minimumHeight = Ui.px(c, Dim.HIT)
        }
        Sheet(c, title, input).apply {
            onConfirm = { done(input.text.toString()) }
        }.show(host)
        input.requestFocus()
    }

    fun editRam(now: Int) {
        val max = data.memory?.max ?: return
        edit(t("RAM thật", "Physical RAM") + " · 1–$max MB", if (now > 0) now.toString() else "", true) {
            val n = it.toIntOrNull()
            if (n == null || n !in 1..max) {
                host.toast(t("Nhập số từ 1 đến $max MB", "Enter a number from 1 to $max MB"))
                editRam(now)
            } else host.change({ data.save(host.spec.byId.getValue(Store.RAM), n) })
        }
    }

    fun packages(list: LinearLayout) {
        val drive = GameDrive(data.slot)
        val status = label(c, Type.NOTE).apply {
            text = t("Đang kiểm tra…", "Checking…")
            minimumHeight = Ui.px(c, Dim.ROW)
        }
        list.addView(status)
        host.load({ components(c, drive) }) { rows ->
            list.removeView(status)
            for ((installed, items) in rows.groupBy { it.installed }) {
                val group = Group(c)
                group.header = if (installed) t("Đã cài", "Installed") else t("Có thể cài", "Available")
                list.addView(group, MATCH, WRAP)
                for (state in items) {
                    val p = state.item
                    val row = Row(c)
                    row.title = p.title
                    val kind = when {
                        state.owned -> t("Vigil đã cài", "Installed by Vigil")
                        installed -> t("Có sẵn trong ổ C", "Already on drive C")
                        else -> p.state()
                    }
                    val use = t(p.data.getString("use"), p.data.getString("en"))
                    row.note = "$kind · $use · ≈%.1f MB".format(p.size / 1e6)
                    if (state.owned || !installed && p.data.getString("trang_thai") != "chua_chay") {
                        val verb = if (state.owned) t("Gỡ", "Remove") else t("Cài", "Install")
                        row.right = PushButton(c, verb).apply {
                            contentDescription = verb + " · " + p.title
                            setOnClickListener {
                                if (state.owned) confirm(p.title + " · " + drive.title(),
                                    t("Gỡ thư mục Java? Game dùng bản này có thể không mở được.",
                                        "Remove this Java folder? Games using it may stop opening.")) {
                                    host.change({ MoiTruong.remove(c, p, drive) })
                                } else install(p, drive)
                            }
                        }
                    }
                    group.add(row)
                }
            }
        }
    }

    private fun install(item: Component, drive: GameDrive) {
        val job = MoiTruong.Job()
        host.install = job
        val progress = label(c).apply { text = t("Đang tải…", "Downloading…") }
        val cancel = PushButton(c, t("Hủy", "Cancel")).apply {
            setOnClickListener {
                if (!job.running) {
                    job.cancel = true
                    isEnabled = false
                    progress.text = t("Đang hủy…", "Cancelling…")
                }
            }
        }
        val panel = host.column().apply {
            setBackgroundColor(Ui.colors(c).window)
            val pad = Ui.px(c, Dim.ROW_PAD)
            setPadding(pad, pad, pad, pad)
            isClickable = true
            addView(label(c, Type.HEAD, 600).apply { text = item.title })
            addView(progress)
            addView(cancel)
        }
        host.runInstall(panel, job) {
            job.install(c, item, drive) { status ->
                host.showProgress(job) {
                    if (!job.cancel) progress.text = status
                    cancel.isEnabled = !job.running && !job.cancel
                }
            }
        }
    }
}
