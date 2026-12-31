package com.vigil.engine

import android.app.Activity
import android.app.ActivityManager
import android.content.Intent
import android.os.Bundle

internal fun Activity.gameRunning() = getSystemService(ActivityManager::class.java)
    .runningAppProcesses.orEmpty().any { it.processName == packageName + ":engine" }

/** Chỉ chuyển mã lối tắt. Đường dẫn và tham số luôn lấy từ kho trên máy. */
abstract class PcHomeActivity : Activity() {
    protected val pcHome get() = packageName == "com.vigil.pc"

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        if (pcHome) forward(intent, state != null)
    }

    override fun onNewIntent(next: Intent?) {
        super.onNewIntent(next)
        if (pcHome && next != null) forward(next, false)
    }

    private fun forward(source: Intent, restored: Boolean) {
        val history = source.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0
        val desktop = Intent(this, DesktopActivity::class.java)
            .addFlags(Intent.FLAG_ACTIVITY_NO_ANIMATION)
        desktop.action = PinnedGame.entry(source.action, restored, history)
        startActivity(desktop)
        finish()
    }
}
