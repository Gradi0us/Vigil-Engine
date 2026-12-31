package com.vigil.engine

import android.content.Context
import android.net.Uri
import org.json.JSONObject
import java.io.File

internal object Saves {
    val folders = listOf("Saved Games", "Documents", "AppData/Roaming", "AppData/LocalLow", "AppData/Local")

    fun recover(c: Context) {
        for (slot in GameDrive.SLOTS) {
            val drive = GameDrive(slot)
            if (drive.path(c.filesDir).isDirectory) recover(c, drive)
        }
    }

    private fun recover(c: Context, drive: GameDrive) {
        for (name in folders) {
            val dir = drive.userFolder(c.filesDir, name)
            // Đích có thể tạm vắng sau khi đổi tên sang bản sao lưu.
            val marker = File(dir.path + ".restore")
            if (java.nio.file.Files.notExists(marker.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)) continue
            MoiTruong.locked(c, "saves") {
                Core.Job().request(6, args = JSONObject().put("dest", dir.path).put("recover", true))
            }
        }
    }

    fun run(c: Context, uri: Uri, index: Int, importing: Boolean, job: Core.Job, drive: GameDrive = GameDrive(0)): File? {
        Core.requireLoaded()
        val dir = drive.userFolder(c.filesDir, folders[index])
        if (importing) dir.parentFile!!.mkdirs() else if (!dir.isDirectory) throw UserFailure(Look.t("Chưa có thư mục save này để xuất.", "There is no save folder to export yet."))
        val mode = if (importing) "r" else "wt"
        return requireNotNull(c.contentResolver.openFileDescriptor(uri, mode)).use { fd ->
            MoiTruong.locked(c, "saves") {
                val result = if (importing) job.request(6, fd = fd.fd, args = JSONObject().put("dest", dir.path))
                    else job.request(5, dir, fd.fd)
                check(result.getBoolean("ok"))
                if (result.isNull("backup")) null else File(result.getString("backup"))
            }
        }
    }
}
