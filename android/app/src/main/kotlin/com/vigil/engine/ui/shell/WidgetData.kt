package com.vigil.engine.ui.shell

import android.app.ActivityManager
import android.content.Context
import android.graphics.Bitmap
import android.os.BatteryManager
import android.os.StatFs
import com.vigil.engine.Look.t
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter
import java.util.Locale
import kotlin.math.roundToInt

internal data class WidgetGame(
    val title: String, val cover: Bitmap? = null, val lastPlayed: LocalDateTime? = null,
    val icon: Bitmap? = null, val play: () -> Unit
)

internal data class WidgetData(
    val now: LocalDateTime, val battery: Int?, val ramUsed: Int?, val driveUsed: Int?,
    val game: WidgetGame? = null
) {
    companion object {
        fun read(c: Context, game: WidgetGame? = null): WidgetData {
            val battery = c.getSystemService(BatteryManager::class.java)
                .getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY).takeIf { it in 0..100 }
            val mem = ActivityManager.MemoryInfo()
            c.getSystemService(ActivityManager::class.java).getMemoryInfo(mem)
            val drive = try {
                val volume = StatFs(c.filesDir.path)
                used(volume.availableBytes, volume.totalBytes)
            } catch (_: IllegalArgumentException) { null }
            return WidgetData(LocalDateTime.now(), battery, used(mem.availMem, mem.totalMem), drive, game)
        }

        fun used(free: Long, total: Long): Int? =
            if (total <= 0 || free !in 0..total) null else ((total - free) * 100.0 / total).roundToInt()
    }
}

internal object WidgetText {
    private val time = DateTimeFormatter.ofPattern("HH:mm", Locale.ROOT)
    private val englishDay = DateTimeFormatter.ofPattern("EEEE", Locale.ENGLISH)
    private val englishMonth = DateTimeFormatter.ofPattern("MMMM", Locale.ENGLISH)
    private val days = arrayOf("THỨ HAI", "THỨ BA", "THỨ TƯ", "THỨ NĂM", "THỨ SÁU", "THỨ BẢY", "CHỦ NHẬT")
    private val date = DateTimeFormatter.ofPattern("dd/MM/uuuu", Locale.ROOT)
    private val shortDate = DateTimeFormatter.ofPattern("MMM d, uuuu", Locale.ENGLISH)

    fun viDay(now: LocalDateTime) = days[now.dayOfWeek.ordinal]
    fun viMonth(now: LocalDateTime) = "Tháng ${now.monthValue}"
    fun day(now: LocalDateTime) = t(viDay(now), now.format(englishDay).uppercase(Locale.ENGLISH))
    fun month(now: LocalDateTime) = t(viMonth(now), now.format(englishMonth))
    fun clock(now: LocalDateTime): String = now.format(time)
    fun played(last: LocalDateTime?, now: LocalDateTime): String {
        if (last == null || last > now) return ""
        val hour = clock(last)
        return when (last.toLocalDate()) {
            now.toLocalDate() -> t("Hôm nay · $hour", "Today · $hour")
            now.toLocalDate().minusDays(1) -> t("Hôm qua · $hour", "Yesterday · $hour")
            else -> t(last.format(date), last.format(shortDate))
        }
    }
}
