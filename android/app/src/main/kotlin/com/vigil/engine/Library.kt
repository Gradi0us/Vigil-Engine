package com.vigil.engine

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

internal object Library {
    private fun ledger(c: Context) = File(c.filesDir, "library")
    private fun load(c: Context): JSONObject {
        val result = Core.Job().request(4, ledger(c), args = JSONObject().put("legacy", File(c.filesDir, "library.json").path))
        return if (result.isNull("data")) JSONObject() else result.getJSONObject("data")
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
            if (!data.isNull(key)) throw UserFailure(Look.t("EXE đã có trong kho", "EXE already in library"))
            data.put(key, JSONObject().put("exe", new.exe.path).put("name", new.name)
                .put("args", JSONArray(new.args)).put("folder", new.folder.path).put("query", new.query))
        }
        Core.Job().request(4, ledger(c), args = JSONObject().put("data", data)).also {
            if (old != null && old.exe.path != new?.exe?.path) PinnedGame.forget(c, old)
        }
    }

    fun scan(dir: File, job: Core.Job, manual: Boolean): List<File> {
        val result = job.request(3, dir, args = JSONObject().put("jars", !manual).put("manual", manual))
        if (manual && result.optBoolean("truncated")) throw UserFailure(Look.t(
            "Chưa quét hết. Hãy chọn thư mục nhỏ hơn hoặc chọn trực tiếp EXE.",
            "Scan incomplete. Choose a smaller folder or select the EXE directly."))
        val games = result.getJSONArray("games")
        val root = dir.canonicalFile.toPath()
        return List(games.length()) { File(dir, games.getJSONObject(it).getString("path")) }
            .filter { it.canonicalFile.toPath().startsWith(root) && it.isFile }
    }

    fun size(dir: File, job: Core.Job) = job.request(8, dir).getLong("bytes")
}
