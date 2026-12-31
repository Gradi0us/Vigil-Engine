package com.vigil.engine.ui.apps.settings

import android.content.Context
import android.content.SharedPreferences
import android.view.View
import com.vigil.engine.*
import com.vigil.engine.ui.theme.Ui
import java.io.File

/** Giữ tham chiếu mạnh tới listener đến khi vỏ rời cửa sổ. */
object SettingsChanges {
    val keys = setOf(Ui.MODE, Ui.ACCENT, Ui.GLASS, Ui.CALM, Ui.START, Ui.DOCK_SIZE,
        Ui.DOCK_ZOOM, Ui.DOCK_HIDE, Ui.MINIMIZE)

    fun observe(shell: View, redraw: (String) -> Unit): AutoCloseable {
        val prefs = Store.prefs(shell.context)
        val listener = SharedPreferences.OnSharedPreferenceChangeListener { _, key ->
            if (key != null && key in keys) redraw(key)
        }
        val binding = object : View.OnAttachStateChangeListener, AutoCloseable {
            override fun onViewAttachedToWindow(v: View) = prefs.registerOnSharedPreferenceChangeListener(listener)
            override fun onViewDetachedFromWindow(v: View) = prefs.unregisterOnSharedPreferenceChangeListener(listener)
            override fun close() {
                onViewDetachedFromWindow(shell)
                shell.removeOnAttachStateChangeListener(this)
            }
        }
        shell.addOnAttachStateChangeListener(binding)
        if (shell.isAttachedToWindow) binding.onViewAttachedToWindow(shell)
        return binding
    }
}

internal fun Words.text() = Look.t(vi, en)

internal data class Profile(
    val mode: String, val mask: Int, val pcMode: String, val pcMask: Int,
    val size: String?, val drive: GameDrive?, val scan: String
)

internal class SettingsData(private val c: Context, val game: File?) {
    val prefs = Store.prefs(c)
    val engine by lazy { EngineControls(c, try { Engine.optList() } catch (_: LinkageError) { emptyList() }) }
    var slot = 0
    var profile: Profile? = null
    var memory: MemoryStats? = null
    var diagnostics = false
    private val exe = game?.extension.equals("exe", true)
    private val launchKey get() = "man." + requireNotNull(game).path

    fun state(): Visibility {
        val hw = HardwareSettings.read(c)
        return Visibility(game != null, exe, profile?.drive?.slot == 0,
            PerformanceReports.available(c), hw.cpu, hw.avx, Store.memory(c, Store.PAGE) != -1,
            profile?.mode.orEmpty())
    }

    fun readProfile(): Profile {
        val pcMode = RuntimeProfiles.mode(c, null)
        val pcMask = RuntimeProfiles.mask(c, null)
        val scan = game?.let { RuntimeProfiles.last(c, it) }
        val status = when (scan?.optString("state")) {
            "unsupported" -> Look.t("Chưa hỗ trợ kiến trúc", "Unsupported architecture")
            "missing" -> Look.t("Thiếu hoặc không tương thích", "Missing or incompatible")
            "partial" -> Look.t("Cần kiểm tra thêm", "Partially verified")
            "scanned" -> Look.t("Đã quét các DLL bắt buộc", "Required DLL scan complete")
            else -> Look.t("Chưa xác minh", "Unverified")
        }
        val count = scan?.optInt("drivers") ?: 0
        val detail = listOf(status, scan?.optString("arch").orEmpty(), scan?.optString("missing").orEmpty(),
            if (count > 0) Look.t("$count tệp .sys, chưa rõ có cần driver", "$count .sys files, need unconfirmed") else "")
            .filter { it.isNotBlank() }.joinToString(" · ")
        return Profile(if (game == null) pcMode else RuntimeProfiles.mode(c, game),
            if (game == null) pcMask else RuntimeProfiles.mask(c, game), pcMode, pcMask,
            game?.let { GameResolution(c.filesDir, it).read() },
            game?.let { runCatching { GameDrive.read(c.filesDir, it) }.getOrNull() }, detail)
    }

    fun value(row: Setting): Any? {
        val k = row.key ?: return slot
        return when (k) {
            "language" -> Store.language(c)
            "diagnostics-enabled" -> diagnostics.takeIf { PerformanceReports.available(c) }
            "screen" -> if (game != null) profile?.size ?: "inherit" else Store.base(c)
            "frame" -> Store.frame(c)
            "metric" -> Store.metricMode(c)
            "mouseCapture" -> prefs.getBoolean(k, prefs.getBoolean("drag", false))
            "man.<path>" -> prefs.all[launchKey] ?: "auto"
            "drive-<id>" -> profile?.drive?.slot
            "mode" -> profile?.mode
            "mask" -> row.bitEnabled(requireNotNull(profile).mask)
            "hw.disabled" -> row.bitEnabled(HardwareSettings.read(c).disabled)
            "hw.cores" -> HardwareSettings.read(c).cores
            "hw.gpu" -> HardwareSettings.read(c).gpu
            "hw.cpu" -> HardwareSettings.read(c).cpu
            TempStorage.KEY -> TempStorage.mode(c)
            "opt.hinh.optics" -> Store.optics(c)
            "opt.hinh.tile" -> Store.ratio(c)
            "opt.hinh.net" -> Store.sharpness(c)
            "opt.hinh.flow" -> Store.flow(c)
            "opt.hinh.fluid" -> Store.fluid(c)
            "opt.gpu.astc" -> Store.compression(c)
            "opt.cpu.cache" -> prefs.getString(k, "auto")
            in Store.memoryKeys -> Store.memory(c, k)
            else -> if (k.startsWith("opt.")) option(k)?.let(engine::checked)
                else prefs.all[k] ?: row.default
        }
    }

    private fun option(key: String) = engine.opts.firstOrNull { it.name == key.removePrefix("opt.") }

    fun choices(row: Setting, current: Any?): List<Option> {
        val inherit = Look.t("Theo máy PC", "Use PC settings")
        return when (row.id) {
            "mode" -> if (game == null) row.options else {
                val pc = row.options.first { it.value == profile?.pcMode }.label.text()
                listOf(Option("inherit", Words("$inherit · $pc"))) + row.options
            }
            "screen" -> if (game == null) row.options else
                listOf(Option("inherit", Words("$inherit · ${Store.base(c).substringAfter('x')}p"))) + row.options
            "slot", "drive-<id>" -> GameDrive.SLOTS.map { Option(it, Words(GameDrive(it).title())) }
            "hw.cores" -> row.options.take(Runtime.getRuntime().availableProcessors().coerceIn(1, 64) + 1)
            Store.RAM, Store.PAGE -> memory?.choices(row, current as Int).orEmpty()
            "opt.hinh.optics" -> if (current == 1) row.options + Option(1, Words("Tự động", "Auto")) else row.options
            else -> row.options
        }
    }

    /** Một tệp lưu cả chế độ và mặt nạ. Chỉ đổi bit được chọn. */
    fun saveProfile(row: Setting, next: Any?) {
        val p = requireNotNull(profile)
        when (row.key) {
            "drive-<id>" -> {
                val exe = requireNotNull(game)
                val drive = if (next == null) GameDrive.containing(c.filesDir, exe) else GameDrive(next as Int)
                drive.save(c.filesDir, exe)
            }
            "screen" -> GameResolution(c.filesDir, requireNotNull(game)).save(next?.takeUnless { it == "inherit" } as String?)
            "mode" -> RuntimeProfiles.save(c, game, next as? String ?: "inherit", p.mask)
            "mask" -> {
                val enabled = next as? Boolean ?: row.bitEnabled(p.pcMask)
                RuntimeProfiles.save(c, game, "custom", row.maskAfter(p.mask, enabled))
            }
            "man.<path>" -> prefs.edit().apply {
                if (next is Boolean) putBoolean(launchKey, next) else remove(launchKey)
            }.apply()
        }
    }

    fun save(row: Setting, next: Any) {
        val k = requireNotNull(row.key)
        when (k) {
            "language" -> Store.setLanguage(c, next as String)
            "diagnostics-enabled" -> if (!PerformanceReports.change(c, next as Boolean))
                throw UserFailure(Look.t("Không thể đổi chẩn đoán", "Could not change diagnostic sharing"))
            "cao" -> engine.fast(next as Boolean)
            "hw.disabled" -> prefs.edit().putInt(k, row.maskAfter(HardwareSettings.read(c).disabled, next as Boolean)).apply()
            "opt.cpu.cache" -> Store.setOpt(c, "cpu.cache", if (next == "auto") null else next == "1")
            "opt.hinh.optics" -> Store.setOptics(c, next as Int, Store.ratio(c))
            "opt.hinh.tile" -> Store.setOptics(c, Store.optics(c), next as Int)
            "opt.hinh.net" -> Store.setSharpness(c, next as Int)
            "opt.hinh.fluid" -> Store.setFluid(c, next as Int)
            "opt.hinh.flow" -> Store.setFlow(c, next as Boolean)
            "opt.gpu.astc" -> Store.setCompression(c, next as Int)
            in Store.memoryKeys -> Store.setMemory(c, k, next as Int)
            else -> if (k.startsWith("opt.")) engine.set(requireNotNull(option(k)), next as Boolean)
                else prefs.edit().apply {
                    when (next) {
                        is Int -> putInt(k, next)
                        is Boolean -> putBoolean(k, next)
                        is String -> putString(k, next)
                    }
                    if (k == Ui.START) putBoolean("home.desktop", next == "desktop")
                }.apply()
        }
        if (k.startsWith("opt.hinh.") || k == "opt.gpu.astc" || k == "opt.cpu.cache" || k in Store.memoryKeys)
            engine.publish()
    }
}
