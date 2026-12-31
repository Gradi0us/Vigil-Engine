package com.vigil.engine.ui.apps.settings

import com.vigil.engine.Look
import com.vigil.engine.ui.kit.AppIcon
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.shell.VigilApp
import com.vigil.engine.ui.shell.WindowHost
import java.io.File

/** Vỏ sở hữu lượt chọn tệp và trình tự khởi động lại tiến trình Desktop. */
class SettingsScope(
    val restart: () -> Unit,
    val storage: (importing: Boolean) -> Unit,
    val openFiles: (File) -> Unit,
    val game: File? = null,
    val languageChanged: (() -> Unit)? = null
)

class SettingsApp(private val scope: SettingsScope) : VigilApp {
    override val id = "settings"
    override val name get() = Look.t("Cài đặt", "Settings")
    override val icon = AppIcon.Kind.SETTINGS
    override val width = Dim.SETTINGS_WIDTH
    override val height = Dim.SETTINGS_HEIGHT
    private var content: SettingsView? = null
    override fun view(host: WindowHost): SettingsView {
        closed()
        return SettingsView(host.activity, SettingsSpec.standard, scope).also {
            content = it
            it.titleChanged = { host.title(name) }
        }
    }
    override fun back() = content?.back() == true
    override fun shown() { content?.refresh() }
    override fun closed() {
        content?.close()
        content = null
    }
}
