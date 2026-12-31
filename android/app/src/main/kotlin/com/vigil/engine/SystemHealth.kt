package com.vigil.engine

import android.app.Activity
import android.app.ActivityManager
import android.content.Context
import android.content.pm.PackageManager
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.os.Build
import android.os.Environment
import android.os.PowerManager
import android.view.Gravity
import android.widget.LinearLayout
import android.widget.TextView
import java.io.File
import java.util.Locale
import kotlin.concurrent.thread

/** Explicit snapshot. Never starts a guest, sends network requests or changes the saved profile. */
internal object SystemHealth {
    enum class Status { PASS, WARNING, ERROR, UNKNOWN }
    private data class Row(val label: String, val status: Status, val detail: String)
    private fun t(vi: String, en: String) = Look.t(vi, en)
    private fun size(bytes: Long) = String.format(Locale.US, "%.1f GiB", bytes.toDouble() / TempStorage.GIB)
    internal fun spaceStatus(bytes: Long): Status = when {
        bytes < 0 -> Status.UNKNOWN
        bytes < 5 * TempStorage.GIB -> Status.ERROR
        bytes < 15 * TempStorage.GIB -> Status.WARNING
        else -> Status.PASS
    }

    private fun snapshot(c: Context): List<Row> {
        val rows = mutableListOf<Row>()
        val unavailable = t("Không có dữ liệu", "No data")
        fun check(label: String, read: () -> Pair<Status, String>) {
            val (status, detail) = runCatching(read).getOrElse { Status.UNKNOWN to unavailable }
            rows.add(Row(label, status, detail))
        }
        check("CPU") {
            val hw = HardwareSettings.read(c)
            val n = Runtime.getRuntime().availableProcessors()
            val count = if (hw.cpu == "custom" && hw.cores > 0) minOf(hw.cores,n) else n
            val supported = "arm64-v8a" in Build.SUPPORTED_ABIS
            val avx = if (hw.environment()["VG_AVX"] == "0") t("AVX tắt", "AVX off") else "AVX2"
            (if (supported) Status.PASS else Status.ERROR) to
                (Build.SUPPORTED_ABIS.firstOrNull().orEmpty() + t(" · $count lõi cấu hình", " · $count configured cores") + " · $avx")
        }
        check("GPU") {
            val version = c.packageManager.systemAvailableFeatures.firstOrNull { it.name == PackageManager.FEATURE_VULKAN_HARDWARE_VERSION }?.version
            val vk = if (version == null) "Vulkan ?" else "Vulkan " + (version shr 22) + "." + ((version shr 12) and 1023)
            Status.UNKNOWN to (vk + " · " + HardwareSettings.read(c).gpu + t(" · Chưa thử DirectX", " · DirectX untested"))
        }
        check("RAM") {
            val m = ActivityManager.MemoryInfo()
            c.getSystemService(ActivityManager::class.java).getMemoryInfo(m)
            (if (m.lowMemory || m.availMem <= m.threshold) Status.WARNING else Status.PASS) to
                (t("Còn ", "Available ") + size(m.availMem) + " / " + size(m.totalMem))
        }
        check("Swap · Commit") {
            val free = File("/proc/meminfo").useLines { lines ->
                lines.firstOrNull { it.startsWith("SwapFree:") }?.substringAfter(':')?.trim()?.substringBefore(' ')?.toLongOrNull()
            }
            Status.UNKNOWN to ((free?.let { t("Swap còn ", "Free swap ") + size(it * 1024) + " · " } ?: "") +
                t("Commit cần đo trong phiên", "Measure commit in the guest"))
        }
        fun disk(title: String, f: File) = check(title) {
            val free = f.usableSpace
            if (f.totalSpace <= 0) Status.UNKNOWN to unavailable else spaceStatus(free) to (t("Còn ", "Free ") + size(free))
        }
        disk(t("Trong máy", "Internal storage"), c.filesDir)
        val external = runCatching { c.externalCacheDirs.filterNotNull().filter {
            Environment.isExternalStorageRemovable(it) && Environment.getExternalStorageState(it) == Environment.MEDIA_MOUNTED
        } }.getOrDefault(emptyList())
        if (external.isEmpty()) check("OTG") { Status.UNKNOWN to t("Chưa tìm thấy ổ", "No drive available") }
        external.forEachIndexed { index, dir -> disk("OTG " + (index + 1), dir) }
        check("TEMP") {
            val env = mutableMapOf<String,String>()
            val mode = TempStorage.mode(c)
            TempStorage.configure(c,env,mode)
            if (env["VG_TEMP_DIR"] != null) Status.PASS to t("Ghi được trên OTG", "OTG write succeeded")
            else {
                val dir = File(c.filesDir,"c/Users/vigil/AppData/Local/Temp")
                if (!dir.isDirectory) Status.UNKNOWN to t("Thư mục chưa khởi tạo", "Folder not initialized")
                else {
                    val ok = runCatching {
                        val f = File.createTempFile("health-", ".tmp", dir)
                        try { f.writeBytes(byteArrayOf(1)); f.length()==1L } finally { require(f.delete()) }
                    }.getOrDefault(false)
                    when {
                        !ok -> Status.ERROR to t("Không ghi được tệp tạm", "Temporary write failed")
                        mode=="external" -> Status.WARNING to t("Đang dùng bộ nhớ trong thay OTG", "Using internal fallback")
                        else -> Status.PASS to t("Ghi được trong máy", "Internal write succeeded")
                    }
                }
            }
        }
        val scan = runCatching { Store.lastRun(c).takeIf { it.length() in 1L..4096L }?.let {
            RuntimeProfiles.last(c,File(it.readText().trim()))
        } }.getOrNull()
        check("Windows Runtime") {
            val missing = scan?.optString("missing").orEmpty().take(180)
            when {
                !Store.runner(c).canRead() -> Status.ERROR to t("Thiếu bộ chạy", "Runner unavailable")
                missing.isNotBlank() -> Status.WARNING to (t("Lần quét gần nhất thiếu ", "Last scan missing ") + missing)
                scan?.optString("state")=="scanned" -> Status.PASS to t("Lần quét import gần nhất đạt", "Last import scan passed")
                else -> Status.UNKNOWN to t("Thiếu kết quả quét DLL đầy đủ", "No complete DLL scan")
            }
        }
        check("Windows Services") {
            Status.UNKNOWN to t("Cần truy vấn SCM trong phiên", "Requires a guest SCM query")
        }
        check(t("Trình điều khiển", "Device drivers")) {
            val count = scan?.optInt("drivers") ?: 0
            Status.UNKNOWN to (t("Tệp .sys lần quét trước", "Last scan .sys files") + " · " + (if (scan == null) "?" else count.toString()) +
                t(" · Chưa thử nạp", " · Load untested"))
        }
        check(t("Mạng Android", "Android network")) {
            val net = c.getSystemService(ConnectivityManager::class.java)
            val active = net.activeNetwork
            val valid = active != null && net.getNetworkCapabilities(active)?.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)==true
            val dns = active?.let { net.getLinkProperties(it)?.dnsServers?.size }
            (if (valid) Status.PASS else Status.WARNING) to
                ((if (valid) t("Có Internet", "Validated") else t("Chưa xác nhận Internet", "Internet unconfirmed")) + " · DNS × " + (dns?.toString() ?: "?"))
        }
        check("TCP · TLS") { Status.UNKNOWN to t("Cần kiểm tra trong game", "Requires a game session") }
        check(t("Nhiệt", "Thermal")) {
            val value = c.getSystemService(PowerManager::class.java).currentThermalStatus
            val status = when(value) {
                0,1 -> Status.PASS
                2,3 -> Status.WARNING
                in 4..6 -> Status.ERROR
                else -> Status.UNKNOWN
            }
            status to t("Mức nhiệt Android $value/6", "Android thermal level $value/6")
        }
        return rows
    }

    fun add(a: Activity, parent: LinearLayout) {
        fun dp(n: Int) = (n * a.resources.displayMetrics.density + .5f).toInt()
        val title = t("Kiểm tra hệ thống", "System Health")
        val button = TextView(a).apply {
            text = "$title  ›"
            textSize = 15f
            setTextColor(Look.TEAL)
            gravity = Gravity.CENTER
            minHeight = dp(48)
            background = Look.press(dp(12).toFloat(), Look.round(0x14FFFFFF, dp(12).toFloat()))
        }
        parent.addView(button, LinearLayout.LayoutParams(-1,-2))
        button.setOnClickListener {
            button.isEnabled = false
            button.text = t("Đang kiểm tra…", "Checking…")
            val context = a.applicationContext
            thread(name="vigil-health", isDaemon=true) {
                val rows = runCatching { snapshot(context) }.getOrDefault(emptyList())
                a.runOnUiThread {
                    button.isEnabled = true
                    button.text = "$title  ›"
                    if (a.isFinishing || a.isDestroyed || !button.isAttachedToWindow) return@runOnUiThread
                    val body = LinearLayout(a).apply { orientation=LinearLayout.VERTICAL }
                    val dialog = GlassDialog(a).setTitle(title).setView(body)
                        .setPositiveButton(t("Đóng", "Close"),null)
                    if (rows.isEmpty()) dialog.setMessage(t("Không có dữ liệu", "No data"))
                    for (row in rows) {
                        val (status,color) = when(row.status) {
                            Status.PASS -> t("Đạt","Pass") to Look.TEAL
                            Status.WARNING -> t("Cảnh báo","Warning") to 0xFFFFC46B.toInt()
                            Status.ERROR -> t("Lỗi","Error") to 0xFFFF8585.toInt()
                            Status.UNKNOWN -> t("Chưa xác minh","Unverified") to Look.DIM
                        }
                        body.addView(TextView(a).apply {
                            text = row.label + "  ·  " + status
                            textSize = 15f
                            setTextColor(color)
                            setPadding(0,dp(10),0,dp(2))
                        })
                        body.addView(TextView(a).apply {
                            text = row.detail
                            textSize = 13f
                            setTextColor(Look.TEXT)
                        })
                    }
                    dialog.show()
                }
            }
        }
    }
}
