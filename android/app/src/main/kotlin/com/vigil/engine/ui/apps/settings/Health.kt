package com.vigil.engine.ui.apps.settings

import android.content.Context
import android.content.pm.PackageManager
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.os.Build
import com.vigil.engine.*
import com.vigil.engine.Look.t
import java.io.File

/** Chỉ đọc trạng thái cục bộ, không gửi truy vấn mạng hay mở chương trình khách. */
internal fun health(c: Context): String = buildString {
    appendLine(DeviceReport.device(c))
    val hw = HardwareSettings.read(c)
    val cpu = hw.environment()
    val cores = cpu["VG_CPU_CORES"] ?: Runtime.getRuntime().availableProcessors().toString()
    appendLine("CPU · ${Build.SUPPORTED_ABIS.firstOrNull()} · $cores · " +
        if (cpu["VG_AVX"] == "0") t("AVX tắt", "AVX off") else "AVX2")
    val version = c.packageManager.systemAvailableFeatures.firstOrNull {
        it.name == PackageManager.FEATURE_VULKAN_HARDWARE_VERSION
    }?.version
    val vk = version?.let { "${it shr 22}.${(it shr 12) and 1023}" } ?: "?"
    appendLine("GPU · ${hw.gpu} · Vulkan $vk · " + t("Chưa thử DirectX", "DirectX untested"))
    appendLine("RAM · " + about(c)["physical"])
    val free = runCatching { File("/proc/meminfo").useLines { lines ->
        lines.firstOrNull { it.startsWith("SwapFree:") }?.substringAfter(':')?.trim()
    } }.getOrNull()
    appendLine(t("Swap còn ", "Free swap ") + (free ?: "—"))
    checkpoint()
    appendLine(temporary(c, false).summary)
    val temp = mutableMapOf<String, String>()
    TempStorage.configure(c, temp, TempStorage.mode(c))
    val location = temp["VG_TEMP_DIR"]?.let(::File) ?: File(c.filesDir, "c/Users/vigil/AppData/Local/Temp")
    val writable = runCatching {
        val probe = File.createTempFile("health-", ".tmp", location)
        try { probe.writeBytes(byteArrayOf(1)); probe.length() == 1L } finally { check(probe.delete()) }
    }.getOrDefault(false)
    appendLine("TEMP · " + if (writable) t("Ghi được", "Writable") else t("Chưa xác nhận ghi được", "Write unverified"))
    checkpoint()
    val scan = Store.lastRun(c).takeIf { it.length() in 1L..4096L }?.let { RuntimeProfiles.last(c, File(it.readText())) }
    appendLine("Windows Runtime · " + when {
        !Store.runner(c).canRead() -> t("Thiếu bộ chạy", "Runner unavailable")
        !scan?.optString("missing").isNullOrBlank() -> t("Thiếu ", "Missing ") + scan?.optString("missing")
        scan?.optString("state") == "scanned" -> t("Đã quét DLL", "DLLs scanned")
        else -> t("Chưa xác minh", "Unverified")
    })
    appendLine(t("Tệp .sys · ", "Driver files · ") + (scan?.optInt("drivers") ?: "—"))
    val net = c.getSystemService(ConnectivityManager::class.java)
    val active = net.activeNetwork
    val valid = net.getNetworkCapabilities(active)?.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED) == true
    appendLine((if (valid) t("Có Internet", "Internet available") else t("Chưa xác nhận Internet", "Internet unverified")) +
        " · DNS × " + (net.getLinkProperties(active)?.dnsServers?.size ?: "?"))
    append(t("Cần kiểm tra trong phiên · Commit, dịch vụ Windows, TCP và TLS",
        "Requires a session · Commit, Windows services, TCP and TLS"))
}
