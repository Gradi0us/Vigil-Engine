package com.vigil.engine

import android.content.Context
import org.json.JSONObject
import java.io.File
import java.security.MessageDigest

internal object RuntimeProfiles {
    internal fun isAdvanced(mode: String) = mode == "standard" || mode == "custom"
    internal fun needsCef(required: List<String>) = required.any {
        it.equals("libcef.dll", ignoreCase = true) || it.equals("qcefview.dll", ignoreCase = true)
    }
    // Bootstrap launchers often leave CEF imports to the versioned child.
    // Only check direct siblings and a bounded set of version directories.
    private val versionFolder = Regex("""\d{1,6}(?:\.\d{1,6}){2,4}""")
    internal fun bundledCef(exe: File): Boolean {
        val dir = exe.parentFile ?: return false
        if (File(dir,"libcef.dll").isFile) return true
        if (!exe.nameWithoutExtension.endsWith("launcher", ignoreCase=true)) return false
        return dir.list().orEmpty().asSequence().filter { versionFolder.matches(it) }
            .take(8).any { File(dir,"$it/libcef.dll").isFile }
    }
    private val modes = setOf("standard", "auto", "full", "custom")
    private fun file(c: Context, game: File?): File {
        val id = game?.let {
            MessageDigest.getInstance("SHA-256").digest(it.absolutePath.toByteArray())
                .joinToString("") { b -> (b.toInt() and 255).toString(16).padStart(2, '0') }
        } ?: "pc"
        return File(c.filesDir, "profile-$id.json")
    }
    private fun read(c: Context, game: File?): Pair<String, Int> {
        val f = file(c, game)
        if (f.isFile) runCatching {
            val row = JSONObject(f.readText())
            val m = row.getString("mode")
            if (m in modes) {
                // A damaged custom mask such as -1 must never enable every
                // optional driver or inherit a more permissive PC setting.
                return m to validatedMask(row.opt("mask"))
            }
        }
        if (game != null) return "inherit" to 0
        val p = Store.prefs(c)
        val keys = listOf("opt.he.driver", "opt.he.dichvu", "opt.ban.chung")
        val legacy = keys.zip(listOf(1, 2, 8)).sumOf { (key, bit) ->
            if (p.all[key]?.toString() == "1") bit else 0
        }
        return if (legacy == 0) "auto" to 0 else "custom" to legacy
    }
    internal fun validatedMask(value: Any?): Int = when (value) {
        is Int -> value.takeIf { it in 0..31 } ?: 0
        is Long -> if (value in 0L..31L) value.toInt() else 0
        else -> 0
    }
    fun mode(c: Context, game: File?) = read(c, game).first
    fun mask(c: Context, game: File?) = read(c, game).second
    fun save(c: Context, game: File?, mode: String, mask: Int) {
        val f = file(c, game)
        if (game != null && mode == "inherit") {
            check(!f.exists() || f.delete())
            return
        }
        require(mode in modes && mask in 0..31)
        f.atomicWrite(JSONObject().put("mode", mode).put("mask", mask).toString())
    }
    private fun statusFile(c: Context, game: File) = File(c.filesDir, file(c, game).name + ".scan")
    fun record(c: Context, game: File, row: JSONObject, flags: Int, missing: List<String>, packages: List<String>) {
        val state = when {
            row.getString("arch") == "?" -> "unknown"
            row.getString("arch") == "arm64" -> "unsupported"
            missing.isNotEmpty() || packages.isNotEmpty() -> "missing"
            row.optBoolean("clr") || row.getJSONArray("invalidDelay").length() > 0 -> "partial"
            else -> "scanned"
        }
        val report = JSONObject().put("state", state).put("mask", flags).put("drivers",row.optInt("driverFiles"))
            .put("arch",row.getString("arch")).put("delayed",row.getJSONArray("delayed").length())
            .put("missing",(missing + packages).distinct().take(5).joinToString(", ")).toString()
        val dest = statusFile(c, game)
        try {
            if (!dest.exists() || dest.readText() != report) dest.atomicWrite(report)
        } catch (_: java.io.IOException) { /* A missing report must not block launch. */ }
    }
    fun last(c: Context, game: File): JSONObject? = runCatching {
        JSONObject(statusFile(c, game).readText())
    }.getOrNull()

    fun observe(c: Context, game: File, row: JSONObject): Int {
        val own = read(c, game)
        val (mode, mask) = if (own.first == "inherit") read(c, null) else own
        val cef = needsCef(row.optJSONArray("required")?.strings().orEmpty()) ||
            (mode == "auto" && bundledCef(game))
        val args = JSONObject().put("mode", mode).put("mask", mask).put("cef", cef)
        val flags = Core.Job().request(9, args = args).getInt("flags")
        // GameNeeds puts only mandatory engine-provided imports here, including
        // transitive ones. Delayed and bundled libraries have separate lists.
        return withAutoHid(mode, flags, row.optJSONArray("engine")?.strings().orEmpty())
    }

    internal fun withAutoHid(mode: String, flags: Int, engineImports: List<String>): Int {
        require(flags in 0..31)
        return if (mode == "auto" && engineImports.any { it.equals("hid.dll", ignoreCase = true) })
            flags or 4 else flags
    }
}
