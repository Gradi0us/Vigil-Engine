package com.vigil.engine

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

internal object GameNeeds {
    private fun inspect(game: File): JSONObject {
        val jar = game.extension.equals("jar", true)
        val main = if (jar) null else binaryInfo(game)
        val arch = main?.arch ?: if (jar) "x64" else "?"
        val files = game.parentFile?.listFiles().orEmpty().associateBy { it.name.lowercase() }
        val local = sortedSetOf<String>()
        val built = sortedSetOf<String>()
        val missing = sortedSetOf<String>()
        val packages = sortedSetOf<String>()
        val imports = main?.imports.orEmpty().toMutableSet()
        val config = files[game.nameWithoutExtension.lowercase() + ".runtimeconfig.json"]
            ?: files.filterKeys { it.endsWith(".runtimeconfig.json") }.values.singleOrNull()
        val runtime = config?.takeIf { it.length() in 1..1048576 }?.let {
            runCatching { JSONObject(it.readText()).optJSONObject("runtimeOptions") }.getOrNull()
        }
        val tfm = runtime?.optString("tfm").orEmpty()
        val frameworks = runtime?.optJSONArray("frameworks") ?: JSONArray()
        runtime?.optJSONObject("framework")?.let { frameworks.put(it) }
        val net8 = tfm == "net8.0" || tfm.startsWith("net8.0-") ||
            (0 until frameworks.length()).any { frameworks.optJSONObject(it)?.optString("version")?.startsWith("8.") == true }
        var net = main?.clr == true || config != null
        if (!jar) for ((name, dll) in files) {
            if (!name.endsWith(".dll")) continue
            val info = binaryInfo(dll) ?: continue
            if (info.arch != arch) continue
            imports.addAll(info.imports)
            net = net || info.clr
        }
        val privateJava = listOf("jre", "runtime").mapNotNull { files[it] }.firstOrNull { it.isDirectory }
        val level = if (jar) javaLevel(game) else 0
        if (jar || imports.any { it == "jvm.dll" || it == "java.dll" }) {
            if (privateJava != null) local.add(privateJava.name)
            else if (jar || "jvm.dll" !in files && "java.dll" !in files)
                packages.add("java" + maxOf(8, level) + "-" + arch)
        }
        if (net) {
            if ("coreclr.dll" in files) local.add("coreclr.dll")
            else if (net8) packages.add("net8-$arch")
            else missing.add(tfm.ifEmpty { ".NET" })
        }
        for (name in imports) {
            val bare = name.removeSuffix(".dll")
            when {
                files[name]?.isFile == true -> local.add(name)
                privateJava != null && bare in setOf("java", "jvm") -> local.add(name)
                bare.startsWith("api-ms-win-") || bare.startsWith("ext-ms-win-") || Engine.builtin(bare) -> built.add(name)
                else -> {
                    missing.add(name)
                    val vc = Regex("(?:msvcp|msvcr|vcruntime|concrt|vcomp|mfc)(100|110|120|140).*").matchEntire(bare)
                    when {
                        vc != null -> packages.add("vc" + vc.groupValues[1] + "-" + arch)
                        bare == "openal32" -> packages.add("openal")
                        bare.matches(Regex("d3dx(?:9|10|11)_\\d+|d3dcompiler_4[0-3]|xinput1_3|xaudio2_7|xactengine3_\\d")) -> packages.add("dx")
                    }
                }
            }
        }
        return JSONObject().put("arch", arch).put("java", level).put("privateJava", privateJava?.name)
            .put("clr", net).put("tfm", tfm).put("engine", JSONArray(built)).put("bundled", JSONArray(local))
            .put("missing", JSONArray(missing)).put("packages", JSONArray(packages))
    }

    private fun cached(c: Context, game: File): JSONObject {
        val hash = game.sha256()
        val file = File(c.filesDir, "moi-truong-game.json")
        fun read() = recover(file, { JSONObject() }) { JSONObject(it) }
        val old = MoiTruong.locked(c, "games") { read().optJSONObject(game.path) }
        if (old?.optString("sha256") == hash) return old
        val row = inspect(game).put("sha256", hash)
        MoiTruong.locked(c, "games") { file.atomicWrite(read().put(game.path, row).toString(2)) }
        return row
    }

    class Plan(val missing: List<Component>, val program: Program?, val warning: String?)
    fun plan(c: Context, p: Program): Plan {
        val row = cached(c, p.exe)
        val catalog = MoiTruong.catalog(c)
        val required = row.getJSONArray("packages").strings()
        val jar = p.exe.extension.equals("jar", true)
        val level = row.getInt("java")
        val java = catalog.sortedBy { it.arch != "x64" }.firstOrNull {
            it.zip && (jar || it.arch == row.getString("arch")) &&
                it.id.substringBefore('-').removePrefix("java").toInt() >= level && it.detected(c)
        }
        val need = catalog.filter { it.id in required && !(it.zip && java != null) && !it.detected(c) }
        val warning = when {
            level > 21 -> Look.t("Cần Java $level. Danh mục chỉ có đến Java 21.", "Java $level required. Only up to Java 21 is available.")
            row.getBoolean("clr") -> Look.t("Engine chưa chạy được .NET. Cần kiểm tra bản runtime.", "The engine cannot run .NET yet. Check the runtime version.")
            row.getString("arch") == "arm64" -> Look.t("Chưa hỗ trợ EXE ARM64", "ARM64 executables are unsupported")
            else -> null
        }
        if (!jar) {
            MoiTruong.selectJava(c, java?.let { File(it.home(c), "bin/java.exe") })
            return Plan(need, p, warning)
        }
        val own = row.optString("privateJava", "")
        val exe = if (own.lowercase() in listOf("jre", "runtime"))
            File(p.exe.parentFile, own).walkTopDown().maxDepth(4).firstOrNull { it.name.equals("java.exe", true) && it.isFile }
        else null
        val launcher = exe ?: java?.let { File(it.home(c), "bin/java.exe") }
        MoiTruong.selectJava(c, launcher)
        return Plan(need, launcher?.let {
            Program(p.name, it, listOf("-jar", winPath(c, p.exe)) + p.args, p.cover, p.library)
        }, warning)
    }
}
