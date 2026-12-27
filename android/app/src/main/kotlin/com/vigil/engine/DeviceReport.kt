package com.vigil.engine

import android.content.Context
import android.os.Build
import android.os.PowerManager
import android.system.Os
import android.system.OsConstants

object DeviceReport {
    fun device(c: Context): String {
        val b = StringBuilder()
        b.append("Vigil Engine ").append(c.packageManager.getPackageInfo(c.packageName, 0).versionName).append('\n')
        b.append(Look.t("Máy: ", "Device: ")).append(Build.MANUFACTURER).append(' ').append(Build.MODEL).append(", Android ").append(Build.VERSION.RELEASE).append(" (API ").append(Build.VERSION.SDK_INT).append(")\n")
        if (Build.VERSION.SDK_INT >= 31) b.append("Chip: ").append(Build.SOC_MANUFACTURER).append(' ').append(Build.SOC_MODEL).append('\n')
        b.append(Look.t("Nhân: ", "Kernel: ")).append(Os.uname().release).append(Look.t(", trang nhớ ", ", page size ")).append(Os.sysconf(OsConstants._SC_PAGESIZE)).append(Look.t(" byte, ", " bytes, ")).append(Runtime.getRuntime().availableProcessors()).append(Look.t(" nhân CPU\n", " CPU cores\n"))
        val power = c.getSystemService(PowerManager::class.java)
        b.append(Look.t("Nhiệt: mức ", "Thermal status: ")).append(power.currentThermalStatus).append(if (power.isPowerSaveMode) Look.t(", ĐANG TIẾT KIỆM PIN", ", battery saver on") else "").append('\n')
        return b.toString()
    }
}
