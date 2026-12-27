package com.vigil.engine

import android.content.Context
import android.net.Uri
import org.json.JSONObject
import java.io.File

internal object Saves {
    val folders = listOf("Saved Games", "Documents", "AppData/Roaming", "AppData/LocalLow", "AppData/Local")

    private fun folder(c: Context, name: String) = File(Store.root(c), "Users/vigil/$name").also {
        require(it.absoluteFile == it.canonicalFile)
    }

    fun recover(c: Context) = MoiTruong.locked(c, "saves") {
        for (name in folders) {
            val dir = folder(c, name)
            Core.Job().request(6, args = JSONObject().put("dest", dir.path).put("recover", true))
        }
    }

    fun run(c: Context, uri: Uri, index: Int, importing: Boolean, job: Core.Job): File? {
        Core.requireLoaded()
        val dir = folder(c, folders[index])
        if (importing) dir.parentFile!!.mkdirs() else require(dir.isDirectory)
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
