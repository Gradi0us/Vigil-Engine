package com.vigil.engine.ui.apps.settings

import android.view.View
import android.widget.LinearLayout
import com.vigil.engine.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.*

internal fun LinearLayout.addGroup(group: Group) {
    addView(group, LinearLayout.LayoutParams(MATCH, WRAP).apply {
        if (childCount > 0) topMargin = px(Dim.GROUP_GAP)
    })
}

internal class SettingsPage(private val host: SettingsView, private val list: LinearLayout) {
    private val c = host.context
    private val data = host.data
    private val actions = host.actions
    val views = mutableMapOf<String, View>()
    val tiles = mutableListOf<ModeTile>()
    private fun px(dp: Number) = Ui.px(c, dp)

    fun fill(rows: List<Setting>) {
        if (rows.firstOrNull()?.section == Section.LOOK) appearance(rows)
        else for ((heading, items) in rows.groupBy { it.group }) {
            val group = Group(c)
            group.header = heading.text()
            for (item in items) group.add(make(item))
            list.addGroup(group)
        }
        when (rows.firstOrNull()?.section) {
            Section.PC -> host.load({ about(c) }) { values -> values.forEach { (key, text) -> note(key, text) } }
            Section.INPUT -> host.load(::devices) { note("devices", it) }
            Section.DISKS -> {
                host.load({ disks(c) }) { note("otg", it) }
                host.load({ temporary(c, false) }) { info ->
                    note("clean", info.summary)
                    (views["clean"] as? Row)?.isEnabled = info.stale > 0
                }
            }
            Section.MEMORY -> host.load({ memoryStats(c) }) { stats ->
                data.memory = stats
                for (item in rows) {
                    val row = views[item.id] as? Row ?: continue
                    val n = data.value(item) as? Int ?: 0
                    val info = stats.detail(item.id, n)
                    if (info.isNotEmpty()) row.note = info
                    if (item.id == Store.RAM || item.id == Store.PAGE) row.right = choice(item, n)
                }
            }
            else -> Unit
        }
    }

    private fun note(id: String, detail: String) { (views[id] as? Row)?.note = detail }

    private fun appearance(rows: List<Setting>) {
        val box = host.column()
        box.setSurface(box.rounded(Ui.colors(c).group, Dim.GROUP_R))
        box.clipToOutline = true
        list.addView(box, MATCH, WRAP)
        for (item in rows) {
            if (box.childCount > 0) box.addView(divider(c), LinearLayout.LayoutParams(MATCH, maxOf(1, px(Dim.HAIRLINE))).apply {
                marginStart = px(Dim.ROW_PAD)
                marginEnd = marginStart
            })
            val view = when (item.id) {
                Ui.MODE -> modePicker(c, item, data.value(item), tiles) { commit(item, it) }
                Ui.ACCENT -> accents(c, item, data.value(item)) { commit(item, it) }
                else -> make(item)
            }
            views[item.id] = view
            box.addView(view, MATCH, WRAP)
        }
    }

    private fun make(item: Setting): Row {
        val row = Row(c)
        views[item.id] = row
        row.title = item.title.text()
        row.note = when (item.id) {
            "scan" -> data.profile?.scan.orEmpty()
            "folders" -> Store.folders(c).joinToString("\n") { it.path }.ifEmpty { t("Chưa thêm thư mục", "No folders added") }
            "extra" -> Store.extra(c)
            "otg", "clean", "devices", "device", "version", "physical", "free", "written" -> t("Đang đọc…", "Reading…")
            "screen" -> if (host.editing) item.note.text() else item.note.text() + " · " + Store.screen(c)
            else -> item.note.text()
        }
        if (row.note.length > 95 && item.kind != Kind.INFO && item.id != "extra") {
            val detail = row.note
            row.info = { actions.info(row.title, detail) }
            row.note = if (item.id == "diagnostics-enabled")
                t("Gửi thông tin phiên chơi tới Firebase.", "Send session details to Firebase.") else ""
        }
        val control = when (item.kind) {
            Kind.INFO -> null
            Kind.ACTION -> actionButton(item)
            Kind.PAGE -> {
                row.onClick = { host.child(item) }
                Emblem(c, Icon.CHEVRON_RIGHT).apply { minimumWidth = px(Dim.HIT); minimumHeight = px(Dim.HIT) }
            }
            Kind.CHOICE -> choice(item, data.value(item))
            Kind.TOGGLE -> Toggle(c).apply {
                val now = data.value(item) as? Boolean
                checked = now == true
                isEnabled = now != null
                contentDescription = item.title.text()
                onChange = { commit(item, it) }
            }
            Kind.SLIDER -> percent(c, item, (data.value(item) as Int).coerceIn(item.range)) { data.save(item, it) }
        }
        if (control != null && (item.restart || host.editing && item.key != null && item.kind != Kind.INFO)) {
            val side = KitLine(c)
            val label = if (item.restart) t("Khởi động lại PC", "Restart PC")
                else if (item.key == "mask" && data.profile?.pcMode != "custom")
                    t("Theo chế độ trình điều khiển của PC", "Use PC driver mode")
                else t("Theo mặc định chung", "Restore default")
            val button = IconButton(c, if (item.restart) Icon.POWER else Icon.RESTART, label + " · " + row.title)
            button.tooltipText = label
            button.setOnClickListener {
                if (item.restart) actions.restart()
                else if (item.key == "mask" && data.profile?.pcMode != "custom") {
                    actions.confirm(label, t("Cả nhóm trình điều khiển sẽ dùng chế độ của PC.",
                        "The entire driver group will follow the PC mode.")) {
                        commit(host.spec.byId.getValue("mode"), null)
                    }
                } else commit(item, null)
            }
            if (item.restart) row.note = listOf(row.note, t("Cần khởi động lại PC", "Restart PC to apply"))
                .filter(String::isNotEmpty).joinToString("\n")
            side.addView(button)
            side.addView(control, WRAP, WRAP)
            row.right = side
        } else row.right = control
        if (item.id == "clean") row.isEnabled = false
        return row
    }

    private fun choice(item: Setting, now: Any?): View {
        val options = data.choices(item, now)
        if (options.isEmpty()) return label(c, Type.NOTE).apply { text = t("Đang đọc…", "Reading…") }
        val at = options.indexOfFirst { it.value == now }
        val labels = options.map { it.label.text() }.toMutableList()
        if (at == -1) labels.add(if (item.id == Store.PAGE) "$now MB" else t("Chọn lại", "Choose again"))
        return PopButton(c, labels).apply {
            index = if (at < 0) labels.lastIndex else at
            contentDescription = item.title.text() + " · " + text
            onChange = applyChange@{
                val value = options.getOrNull(it)?.value ?: return@applyChange
                if (item.id == Store.RAM && value == "custom") {
                    index = if (at < 0) labels.lastIndex else at
                    actions.editRam(now as Int)
                } else commit(item, value)
            }
        }
    }

    private fun actionButton(item: Setting): View {
        val verb = when (item.id) {
            "reset" -> t("Đặt lại", "Reset")
            "clean" -> t("Dọn", "Clear")
            "otg" -> t("Quét lại", "Refresh")
            "extra" -> t("Sửa", "Edit")
            "import" -> t("Nhập", "Import")
            "export", "report" -> t("Xuất", "Export")
            "health" -> t("Kiểm tra", "Check")
            else -> t("Mở", "Open")
        }
        return PushButton(c, verb).apply {
            contentDescription = item.title.text()
            setOnClickListener { actions.perform(item) }
        }
    }

    private fun commit(item: Setting, next: Any?) {
        when {
            item.id == "slot" -> { data.slot = next as Int; host.redraw() }
            host.editing || item.key == "mask" || item.key == "mode" ->
                host.change({ data.saveProfile(item, next) })
            item.key in Store.memoryKeys || item.id == "diagnostics-enabled" || item.id == "language" ->
                host.change({ data.save(item, requireNotNull(next)) }, item.id == "language")
            else -> {
                data.save(item, requireNotNull(next))
                if (item.id in listOf(Ui.MODE, Ui.ACCENT, Ui.CALM)) host.redraw(true)
                else if (item.id in listOf("hw.cpu", "hw.avx", "cao", "drag", "screen", "storage.temp.mode"))
                    host.redraw()
            }
        }
    }
}
