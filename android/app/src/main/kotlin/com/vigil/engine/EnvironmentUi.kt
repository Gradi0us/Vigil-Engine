package com.vigil.engine

import android.app.Activity
import android.app.AlertDialog
import android.widget.CheckBox
import android.widget.Toast
import java.util.concurrent.CancellationException
import kotlin.concurrent.thread

internal class EnvironmentUi(private val a: Activity) {
    private fun t(vi: String, en: String) = Look.t(vi, en)
    private fun post(block: () -> Unit) = a.runOnUiThread { if (!a.isFinishing && !a.isDestroyed) block() }
    private fun tell(text: String) = Toast.makeText(a, text, Toast.LENGTH_LONG).show()

    fun <T> work(action: () -> T, done: (T) -> Unit) {
        thread(name = "runtime") {
            try {
                val value = action()
                post { done(value) }
            } catch (e: Exception) {
                post { tell(t("Không hoàn tất được. ", "Could not finish. ") + (e.message ?: e.javaClass.simpleName)) }
            }
        }
    }

    fun remove(p: Component, refresh: () -> Unit) {
        AlertDialog.Builder(a).setTitle(p.title)
            .setMessage(t("Gỡ thư mục Java do ứng dụng giải nén? Game dùng bản này có thể không mở được.",
                "Remove the Java folder extracted by this app? Games using it may stop opening."))
            .setNegativeButton(t("Huỷ", "Cancel"), null)
            .setPositiveButton(t("Gỡ", "Remove")) { _, _ ->
                work({ MoiTruong.remove(a, p) }) { refresh() }
            }.show()
    }

    fun install(items: List<Component>, finished: (Boolean) -> Unit) {
        val box = AlertDialog.Builder(a).setTitle(items.first().title).setMessage("…")
            .setCancelable(false).setNegativeButton(t("Huỷ", "Cancel"), null).show()
        val cancel = box.getButton(AlertDialog.BUTTON_NEGATIVE)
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
                    job.install(a, p) { status -> post {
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
                    else -> t("Chưa xác nhận được cài đặt. ", "Could not verify installation. ") + (error.message ?: error.javaClass.simpleName)
                })
                finished(result.isSuccess)
            }
        }
    }

    fun open(p: Program, launch: (Program) -> Unit) {
        fun start(plan: GameNeeds.Plan) {
            if (plan.program == null) tell(plan.warning ?: t("Không tìm thấy java.exe phù hợp", "No compatible java.exe found"))
            else launch(plan.program)
        }
        val key = "skip.runtime." + p.exe.path
        val prefs = Store.prefs(a)
        work({ GameNeeds.plan(a, p) }) { plan ->
            if (plan.missing.isEmpty() || prefs.getBoolean(key, false)) {
                if (plan.program != null) plan.warning?.let { tell(it) }
                start(plan)
            } else {
                val names = plan.missing.joinToString(", ") { it.title + " (" + it.state() + ")" }
                val skip = CheckBox(a).apply { text = t("Không hỏi lại cho game này", "Don't ask again for this game") }
                AlertDialog.Builder(a).setTitle(p.name).setView(skip)
                    .setMessage(t("Game này cần $names. Tải và cài?", "This game needs $names. Download and install?") +
                        (plan.warning?.let { "\n$it" } ?: ""))
                    .setNegativeButton(t("Vẫn mở", "Open anyway")) { _, _ -> start(plan) }
                    .setPositiveButton(t("Cài", "Install")) { _, _ ->
                        install(plan.missing) { ok -> if (ok) work({ GameNeeds.plan(a, p) }, ::start) }
                    }.setOnDismissListener { if (skip.isChecked) prefs.edit().putBoolean(key, true).apply() }.show()
            }
        }
    }
}
