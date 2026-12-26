package com.vigil.engine

import android.content.Context
import android.hardware.usb.UsbManager
import android.os.Build
import android.os.Environment
import android.os.StatFs
import android.os.storage.StorageManager
import java.io.File

/** Ổ rời và thiết bị cắm qua OTG: đang có gì, chương trình nào đang dùng. Đọc tệp nên gọi ở luồng phụ. */
object Otg {
    class Disk(val name: String, val dir: File?, val free: Long, val total: Long, val by: List<String>)

    /** Thư mục của các ổ rời đã sẵn sàng, không đọc đĩa. */
    fun places(c: Context): List<Pair<String, File>> = volumes(c).mapNotNull { (name, dir, ready) -> if (ready && dir != null) name to dir else null }

    fun disks(c: Context): List<Disk> = volumes(c).map { (name, dir, ready) ->
        if (!ready || dir == null) return@map Disk(name, null, 0, 0, emptyList())
        val s = try { StatFs(dir.path) } catch (_: IllegalArgumentException) { return@map Disk(name, null, 0, 0, emptyList()) } // vừa rút ra
        Disk(name, dir, s.availableBytes, s.totalBytes, users(dir))
    }

    /** Tay cầm, chuột, bàn phím, bộ chia... Ổ đĩa đã có ở trên nên bỏ. */
    fun gadgets(c: Context): List<String> {
        val all = try { c.getSystemService(UsbManager::class.java)?.deviceList?.values.orEmpty() } catch (_: RuntimeException) { emptyList() }
        return all.filter { d -> (0 until d.interfaceCount).none { d.getInterface(it).interfaceClass == 8 } }
            .map { d -> d.productName?.trim()?.takeIf { it.isNotEmpty() } ?: "USB %04X:%04X".format(d.vendorId, d.productId) }.distinct()
    }

    private fun volumes(c: Context): List<Triple<String, File?, Boolean>> = c.getSystemService(StorageManager::class.java).storageVolumes.filter { it.isRemovable && !it.isPrimary }.map { v ->
        val dir = (if (Build.VERSION.SDK_INT >= 30) v.directory else null) ?: v.uuid?.let { File("/storage/$it") }
        Triple(v.getDescription(c), dir, v.state == Environment.MEDIA_MOUNTED || v.state == Environment.MEDIA_MOUNTED_READ_ONLY)
    }

    /** Thư mục trên ổ mà các tiến trình của app đang mở tệp trong đó, thường là tên game. */
    private fun users(dir: File): List<String> {
        val head = dir.path + "/"; val out = LinkedHashSet<String>()
        for (p in File("/proc").listFiles().orEmpty()) {
            if (p.name.toIntOrNull() == null) continue
            for (fd in File(p, "fd").list().orEmpty()) {
                val to = try { android.system.Os.readlink("${p.path}/fd/$fd") } catch (_: android.system.ErrnoException) { continue }
                if (to.startsWith(head)) out.add(to.substring(head.length).substringBefore('/'))
            }
        }
        return out.toList()
    }
}
