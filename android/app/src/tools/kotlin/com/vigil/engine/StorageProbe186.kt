package com.vigil.engine

import android.content.Context
import android.content.pm.ApplicationInfo
import android.os.Environment
import android.os.Process
import org.json.JSONObject
import java.io.File
import java.io.RandomAccessFile
import java.util.UUID

/** Debug-only, private one-shot request. No external Intent can select a program. */
internal object StorageProbe186 {
    private fun request(c: Context) = File(c.filesDir, "qa186.request")
    fun pending(c: Context) =
        (c.applicationInfo.flags and ApplicationInfo.FLAG_DEBUGGABLE) != 0 && request(c).isFile

    fun run(c: Context): String {
        check(pending(c))
        val id = UUID.randomUUID().toString()
        val marker = File(c.filesDir, "qa186-$id.request")
        check(request(c).renameTo(marker))
        val report = JSONObject().put("uid", Process.myUid()).put("session", id)
        val result = File(c.filesDir, "qa186.json")
        result.delete()
        val work = File(c.cacheDir, "qa186-$id")
        var owned = false
        try {
            require(marker.length() in 1L..4096L)
            val game = File(marker.readText().trim())
            require(game.isAbsolute && game.extension.equals("exe", true))
            check(work.mkdir())
            owned = true
            val exe = File(work, "ref185fs.exe")
            c.assets.open(exe.name).use { input -> exe.outputStream().use { input.copyTo(it) } }
            report.put("internal", probe(c, work, exe, "internal", null))
            val volume = Otg.places(c).map { it.second }.firstOrNull {
                game.path.startsWith(it.path + "/")
            } ?: error("no matching mounted removable volume")
            require(game.canonicalPath.startsWith(volume.canonicalPath + "/"))
            report.put("gameRead", runCatching {
                RandomAccessFile(game, "r").use {
                    check(it.read() == 77 && it.read() == 90)
                    it.seek(it.length() - 1)
                    check(it.read() >= 0)
                    true
                }
            }.getOrDefault(false))
            check(Environment.getExternalStorageState(volume) == Environment.MEDIA_MOUNTED) {
                "read-only or unmounted"
            }
            // Only remove our own empty directory. Do not traverse removable media on failure.
            val scratch = File(volume, "VigilQA-$id")
            check(scratch.mkdir()) { "cannot create removable scratch directory" }
            try {
                check(scratch.canonicalFile.parentFile == volume.canonicalFile)
                report.put("otg", probe(c, work, exe, "otg", "Z:" + scratch.path + "/"))
            } finally {
                report.put("otgClean", scratch.delete())
            }
        } catch (e: Exception) {
            report.put("blocked", e.javaClass.simpleName)
            if (e is IllegalStateException) report.put("reason", e.message)
        } finally {
            marker.delete()
            if (owned) report.put("cacheClean", work.deleteRecursively())
            val tmp = File(c.filesDir, "qa186-$id.json")
            tmp.writeText(report.toString())
            check(tmp.renameTo(result))
        }
        return "QA 186 · " + result.name
    }

    private fun probe(c: Context, work: File, exe: File, name: String, target: String?): JSONObject {
        val root = File(work, name)
        check(root.mkdir())
        val runner = Store.runner(c)
        val env = mapOf("HOME" to work.path, "TMPDIR" to work.path, "VIGIL_ROOT" to root.path,
            "VIGIL_CHILD" to runner.path, "VIGIL_SCREEN_BACKEND" to "headless",
            "LD_LIBRARY_PATH" to c.applicationInfo.nativeLibraryDir)
        val args = listOf("--root", root.path, exe.path) + listOfNotNull(target)
        val run = Runner.program(runner, args, env, work, 60)
        val cases = JSONObject()
        var duplicates = 0
        run.out.lineSequence().forEach { line ->
            val fields = line.trim().split(' ', limit = 3)
            if (fields.size == 3 && fields[0] == "CASE" && fields[1].startsWith("fs185.")) {
                if (cases.has(fields[1])) duplicates++
                cases.put(fields[1], fields[2])
            }
        }
        return JSONObject().put("code", run.code).put("timeout", run.cut).put("ms", run.ms)
            .put("duplicates", duplicates).put("count", cases.length()).put("cases", cases)
    }
}
