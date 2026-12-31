package com.vigil.engine

import android.app.Activity
import android.widget.Toast
import java.util.concurrent.CancellationException
import kotlin.concurrent.thread

internal class EnvironmentUi(
    private val a: Activity,
    private val active: () -> Boolean = { true },
    private val abort: () -> Unit = {}
) {
    private var promptDialog: GlassDialog? = null
    fun closePrompt() {
        promptDialog?.dismiss()
        promptDialog = null
    }

    private fun t(vi: String, en: String) = Look.t(vi, en)
    private fun post(block: () -> Unit) = a.runOnUiThread { if (!a.isFinishing && !a.isDestroyed) block() }
    private fun tell(text: String) = Toast.makeText(a, text, Toast.LENGTH_LONG).show()

    fun <T> work(action: () -> T, done: (T) -> Unit) {
        thread(name = "runtime") {
            try {
                val value = action()
                post { if (active()) done(value) }
            } catch (e: Exception) {
                post { if (active()) { abort(); tell(e.userText()) } }
            }
        }
    }

    fun remove(p: Component, drive: GameDrive, refresh: () -> Unit) {
        GlassDialog(a).setTitle(p.title + " · " + drive.title())
            .setMessage(t("Gỡ thư mục Java do ứng dụng giải nén? Game dùng bản này có thể không mở được.",
                "Remove the Java folder extracted by this app? Games using it may stop opening."))
            .setNegativeButton(t("Huỷ", "Cancel"), null)
            .setPositiveButton(t("Gỡ", "Remove")) { _, _ ->
                work({ MoiTruong.remove(a, p, drive) }) { refresh() }
            }.show()
    }

    fun install(items: List<Component>, drive: GameDrive = GameDrive(0), finished: (Boolean) -> Unit) {
        val box = GlassDialog(a).setTitle(items.first().title).setMessage("…")
            .setCancelable(false).setNegativeButton(t("Huỷ", "Cancel"), null).show()
        val cancel = box.getButton(android.content.DialogInterface.BUTTON_NEGATIVE)
        val job = MoiTruong.Job()
        cancel.setOnClickListener {
            job.cancel = true
            cancel.isEnabled = false
            box.setMessage(t("Đang huỷ…", "Cancelling…"))
        }
        thread(name = "runtime-install") {
            val result = runCatching {
                for (p in items) {
                    job.running = false
                    job.install(a, p, drive) { status -> post {
                        box.setTitle(p.title)
                        cancel.isEnabled = !job.running && !job.cancel
                        if (!job.cancel) box.setMessage(status)
                    } }
                }
            }
            post {
                box.dismiss()
                val error = result.exceptionOrNull()
                tell(when (error) {
                    null -> t("Đã cài và tìm thấy tệp cần thiết", "Installed and verified the expected files")
                    is CancellationException -> t("Đã huỷ. Bấm Cài để tiếp tục.", "Cancelled. Tap Install to resume.")
                    else -> t("Chưa xác nhận được cài đặt. ", "Could not verify installation. ") + error.userText()
                })
                finished(result.isSuccess)
            }
        }
    }

    fun open(p: Program, drive: GameDrive? = null, launch: (Program) -> Unit) {
        fun start(plan: GameNeeds.Plan) {
            if (plan.program == null) {
                abort()
                tell(plan.warning ?: t("Không tìm thấy java.exe phù hợp", "No compatible java.exe found"))
            }
            else launch(plan.program)
        }
        val currentDrive = try { drive ?: GameDrive.read(a.filesDir, p.exe) }
        catch (e: Exception) { abort(); tell(e.userText()); return }
        val key = "ack.runtime.183." + currentDrive.slot + "." + p.exe.path
        val prefs = Store.prefs(a)
        work({ GameNeeds.plan(a, p, currentDrive) }) { plan ->
            if (plan.missing.isEmpty() && plan.warning == null) {
                prefs.edit().remove(key).apply()
                start(plan)
            } else if (plan.program != null && prefs.getString(key, null) == plan.warningKey) {
                start(plan)
            } else {
                val names = plan.missing.joinToString(", ") { it.title + " (" + it.state() + ")" }
                val prompt = if (names.isEmpty()) "" else
                    t("Game này cần $names. Tải và cài?", "This game needs $names. Download and install?")
                val box = GlassDialog(a).setTitle(p.name + " · " + currentDrive.title())
                    .setMessage(listOfNotNull(prompt.takeIf { it.isNotEmpty() }, plan.warning).joinToString("\n"))
                if (plan.program != null) box.setNegativeButton(t("Vẫn mở", "Open anyway")) { _, _ ->
                    // The OTG device may have been removed or replaced while
                    // the warning was visible. Never acknowledge a different scan.
                    work({ GameNeeds.plan(a, p, currentDrive) }) { current ->
                        if (current.warningKey == plan.warningKey && current.program != null) {
                            prefs.edit().putString(key, current.warningKey).apply()
                            start(current)
                        } else open(p, currentDrive, launch)
                    }
                } else box.setNegativeButton(t("Huỷ", "Cancel")) { _, _ -> abort() }
                if (plan.missing.isNotEmpty()) box.setPositiveButton(t("Cài", "Install")) { _, _ ->
                    install(plan.missing, currentDrive) { ok ->
                        if (active()) {
                            if (ok) work({ GameNeeds.plan(a, p, currentDrive) }, ::start)
                            else abort()
                        }
                    }
                }
                promptDialog = box.setOnCancelListener { if (active()) abort() }.show()
            }
        }
    }
}
