package com.vigil.engine

import android.app.Application
import android.content.Context
import android.system.ErrnoException
import android.system.Os
import android.util.Log

open class App : Application() {
    override fun attachBaseContext(base: Context) {
        super.attachBaseContext(base)
        Look.initLanguage(base)
        if (android.os.Build.VERSION.SDK_INT < 29) return
        val file = when { getProcessName().endsWith(":engine") -> Store.envFile(this); getProcessName().endsWith(":desk") -> Store.deskEnv(this); else -> return }
        // Vài phần của engine đọc biến môi trường ngay lúc nạp thư viện, nên đặt biến trước rồi mới nạp
        try {
            file.takeIf { it.isFile }?.readLines()?.forEach { row ->
                val at = row.indexOf('=')
                if (at > 0) Os.setenv(row.substring(0, at), row.substring(at + 1), true)
            }
        } catch (e: ErrnoException) { Log.w("vigil", "không đặt được biến môi trường", e) }
        Engine.load()
    }
}
