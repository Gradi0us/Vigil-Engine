package com.vigil.engine

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.nio.file.Files as Nio

internal object Library {
    private fun ledger(c: Context) = File(c.filesDir, "library.json")
    private fun load(c: Context): JSONObject {
        val f = ledger(c)
        if (!f.exists()) return JSONObject()
        require(f.length() in 1..1048576)
        val data = Core.Job().request(4, f, args = JSONObject().put("action", "read"))
        return data?.getJSONObject("data") ?: JSONObject(f.readText())
    }

    fun read(c: Context, out: MutableMap<String, Program>): Set<String> = MoiTruong.locked(c, "library") {
        val data = load(c)
        val hidden = mutableSetOf<String>()
        for (key in data.keys()) {
            val row = data.optJSONObject(key)
            if (row == null) hidden.add(key)
            else out[key] = Program(row.getString("name"), File(row.getString("exe")),
                row.getJSONArray("args").strings(), library = true, folder = File(row.getString("folder")),
                query = row.optString("query"))
        }
        hidden
    }

    fun change(c: Context, old: Program?, new: Program?) = MoiTruong.locked(c, "library") {
        val data = load(c)
        // Dấu ẩn chặn cả lối tắt và mục do bộ quét tự tìm lại.
        if (old != null) data.put(old.exe.path.lowercase(), JSONObject.NULL)
        if (new != null) {
            val key = new.exe.path.lowercase()
            require(data.isNull(key)) { Look.t("EXE đã có trong kho", "EXE already in library") }
            data.put(key, JSONObject().put("exe", new.exe.path).put("name", new.name)
                .put("args", JSONArray(new.args)).put("folder", new.folder.path).put("query", new.query))
        }
        require(data.length() <= 2000 && data.toString().toByteArray().size <= 1048576)
        val f = ledger(c)
        if (Core.Job().request(4, f, args = JSONObject().put("action", "write").put("data", data)) == null)
            f.atomicWrite(data.toString())
    }

    fun scan(dir: File, job: Core.Job): List<File> {
        val list = job.request(3, dir)?.getJSONArray("games")
        if (list != null) return List(minOf(list.length(), 256)) { list.getJSONObject(it) }
            .sortedByDescending { it.optInt("score") }.map { File(it.getString("exe")) }
            .filter { it.canonicalPath.startsWith(dir.canonicalPath + "/") && it.isFile && it.extension.equals("exe", true) }
        val found = mutableListOf<File>()
        Nio.walk(dir.toPath(), 10).use { paths ->
            for (path in paths.iterator()) {
                job.check()
                val f = path.toFile()
                if (f.extension.equals("exe", true) && !Nio.isSymbolicLink(path) && f.isFile) found.add(f)
                if (found.size == 256) break
            }
        }
        return found.sortedWith(compareBy<File> { Programs.dull.matches(it.name) }.thenByDescending { it.length() })
    }

    fun size(dir: File, job: Core.Job): Long {
        job.request(8, dir)?.let { return it.getLong("bytes") }
        var total = 0L
        Nio.walk(dir.toPath(), 64).use { paths ->
            for (path in paths.iterator()) {
                job.check()
                if (!Nio.isSymbolicLink(path) && Nio.isRegularFile(path)) total += Nio.size(path)
            }
        }
        return total
    }
}
