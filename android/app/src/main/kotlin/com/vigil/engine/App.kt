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
        // PC runs its desktop in :desk. The PC reporting process never opens saves.
        if ((getProcessName() == packageName && packageName != "com.vigil.pc") || getProcessName().endsWith(":desk")) {
            try { Saves.recover(this) } catch (e: Exception) {
                android.widget.Toast.makeText(this, Look.t("Lỗi kiểm tra save · ", "Save check failed · ") + e.userText(),
                    android.widget.Toast.LENGTH_LONG).show()
            }
            DotNet.start(this)
        }
        val file = when { getProcessName().endsWith(":engine") -> Store.envFile(this); getProcessName().endsWith(":desk") -> Store.deskEnv(this); else -> return }
        // Vài phần của engine đọc biến môi trường ngay lúc nạp thư viện, nên đặt biến trước rồi mới nạp
        try {
            Os.setenv("VIGIL_RESULTS", Store.results(this).absolutePath, true)
            if (packageName == "com.vigil.pc" && getProcessName().endsWith(":desk")) {
                Launch.desktopEnv(this).forEach { (key, value) -> Os.setenv(key, value, true) }
            } else file.takeIf { it.isFile }?.readLines()?.forEach { row ->
                val at = row.indexOf('=')
                if (at > 0) Os.setenv(row.substring(0, at), row.substring(at + 1), true)
            }
        } catch (e: ErrnoException) { Log.w("vigil", "không đặt được biến môi trường", e) }
        // Android does not provide resolv.conf. Preserve private DNS and
        // restricted network modes by leaving those lookups to the OS.
        try {
            val cm = base.getSystemService(android.net.ConnectivityManager::class.java)
            val link = cm?.activeNetwork?.let { cm.getLinkProperties(it) }
            val servers = link?.takeUnless { it.isPrivateDnsActive }?.dnsServers.orEmpty()
                .mapNotNull { it.hostAddress }.distinct().take(4)
            Os.setenv("VIGIL_ANDROID_DNS", servers.joinToString(","), true)
        } catch (e: Exception) {
            Log.w("Vigil", "DNS configuration unavailable", e)
        }
        Engine.load()
    }
}
