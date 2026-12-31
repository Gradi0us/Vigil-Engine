package com.vigil.engine

import android.content.Context
import android.system.Os
import android.system.OsConstants
import java.security.MessageDigest
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

internal object GameNeeds {
    private fun inspect(game: File, files: Map<String, File>): JSONObject {
        val jar = game.extension.equals("jar", true)
        val main = if (jar) null else binaryInfo(game)
        val arch = main?.arch ?: if (jar) "x64" else "?"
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
        val delayed = main?.delayed.orEmpty().toMutableSet()
        val invalid = sortedSetOf<String>()
        if (main?.invalidDelay == true) invalid.add(game.name)
        val incompatible = sortedSetOf<String>()
        val pending = java.util.ArrayDeque(imports)
        while (pending.isNotEmpty()) {
            val name = pending.removeFirst()
            if (!name.endsWith(".dll")) continue
            val dll = files[name] ?: continue
            val info = binaryInfo(dll)
            if (info == null || info.arch != arch) {
                incompatible.add(name)
                continue
            }
            for (child in info.imports) if (imports.add(child)) pending.add(child)
            delayed.addAll(info.delayed)
            if (info.invalidDelay) invalid.add(name)
            net = net || info.clr
        }
        delayed.removeAll(imports)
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
                name in incompatible -> missing.add(name)
                files[name]?.isFile == true -> local.add(name)
                privateJava != null && bare in setOf("java", "jvm") -> local.add(name)
                Engine.builtin(bare) -> built.add(name)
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
            .put("driverFiles", files.keys.count { it.endsWith(".sys") })
            .put("delayed", JSONArray(delayed.sorted())).put("invalidDelay", JSONArray(invalid))
            .put("incompatible", JSONArray(incompatible)).put("required", JSONArray(imports.sorted()))
            .put("missing", JSONArray(missing)).put("packages", JSONArray(packages))
    }

    // Metadata is only a cache key. Never reuse it to authenticate a download.
    private fun identity(file: File, directory: Boolean = false): String {
        val st = try { Os.stat(file.path) } catch (_: android.system.ErrnoException) { return "" }
        if (directory && !OsConstants.S_ISDIR(st.st_mode)) return ""
        return "${st.st_dev}:${st.st_ino}:${st.st_size}:${st.st_mtime}:${st.st_ctime}"
    }

    private fun digest(value: String) = MessageDigest.getInstance("SHA-256")
        .digest(value.toByteArray()).joinToString("") { (it.toInt() and 255).toString(16).padStart(2, '0') }

    internal fun verifyReadable(game: File) {
        val issue = LaunchReadiness.check(game) ?: return
        android.util.Log.w("VigilProfile", "preflight=$issue")
        throw UserFailure(when (issue) {
            LaunchReadiness.Failure.BAD_HEADER -> Look.t("Tệp EXE không có chữ ký MZ. Kiểm tra bản sao game.", "Missing EXE MZ signature. Check the game copy.")
            LaunchReadiness.Failure.TRUNCATED -> Look.t("Tệp game trống hoặc quá ngắn. Kiểm tra bản sao game.", "Empty or truncated game file. Check the game copy.")
            LaunchReadiness.Failure.CHANGED -> Look.t("Tệp đang thay đổi. Chờ sao chép xong rồi mở lại.", "File changed while reading. Finish copying before launch.")
            LaunchReadiness.Failure.UNAVAILABLE -> Look.t("Không đọc được game. Kiểm tra ổ lưu trữ và quyền truy cập.", "Cannot read game. Check storage and permissions.")
        })
    }

    internal fun cached(c: Context, game: File): JSONObject {
        verifyReadable(game)
        val unavailable = UserFailure(Look.t("Không đọc được game. Kiểm tra ổ lưu trữ.", "Game unavailable. Check the storage device."))
        val dir = game.parentFile ?: throw unavailable
        val id = identity(game)
        val parent = identity(dir, true)
        if (id.isEmpty() || parent.isEmpty() || !game.isFile) throw unavailable
        val file = File(c.filesDir, "moi-truong-game.json")
        fun read() = recover(file, { JSONObject() }) { JSONObject(it) }
        val old = MoiTruong.locked(c, "games") { read().optJSONObject(game.path) }
        fun stamp(names: List<String>): String = digest(names.joinToString("\n") {
            check(it != "." && it != ".." && '/' !in it)
            "$it=${identity(File(dir, it))}"
        })
        if (old != null && old.has("driverFiles") && old.optInt("schema") == 183 && old.optString("identity") == id &&
            old.optString("parent") == parent && old.optString("stamp") == stamp(old.getJSONArray("watch").strings()))
            return old
        val files = dir.listFiles()?.associateBy { it.name.lowercase() } ?: throw unavailable
        val row = inspect(game, files).put("identity", id).put("parent", parent).put("schema", 183)
        val names = row.getJSONArray("required").strings().toSet()
        val watch = files.filterKeys { it in names || it.endsWith(".runtimeconfig.json") ||
            it == "coreclr.dll" || it == "jre" || it == "runtime" }.values.map { it.name }.sorted()
        row.put("watch", JSONArray(watch)).put("stamp", stamp(watch))
        if (identity(game) != id || identity(dir, true) != parent) throw unavailable
        if (row.getString("arch") != "?" && identity(dir, true) == parent)
            MoiTruong.locked(c, "games") { file.atomicWrite(read().put(game.path, row).toString()) }
        return row
    }

    class Plan(val missing: List<Component>, val program: Program?, val warning: String?, val warningKey: String)
    fun plan(c: Context, p: Program, drive: GameDrive = GameDrive.read(c.filesDir, p.exe)): Plan {
        val t0 = android.os.SystemClock.elapsedRealtimeNanos()
        val row = cached(c, p.exe)
        val t1 = android.os.SystemClock.elapsedRealtimeNanos()
        val flags = RuntimeProfiles.observe(c, p.exe, row)
        if (c.applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0) {
            val resolve = (android.os.SystemClock.elapsedRealtimeNanos() - t1) / 1000
            android.util.Log.i("VigilProfile", "preflight=readable mask=$flags scan_us=${(t1-t0)/1000} resolve_us=$resolve")
        }
        val catalog = MoiTruong.catalog(c)
        val required = row.getJSONArray("packages").strings()
        val jar = p.exe.extension.equals("jar", true)
        val level = row.getInt("java")
        val java = catalog.sortedBy { it.arch != "x64" }.firstOrNull {
            it.zip && (jar || it.arch == row.getString("arch")) &&
                it.id.substringBefore('-').removePrefix("java").toInt() >= level && it.detected(c, drive)
        }
        val need = catalog.filter { it.id in required && !(it.zip && java != null) && !it.detected(c, drive) }
        val arch = row.getString("arch")
        val bad = row.getJSONArray("incompatible").strings().take(4).joinToString(", ")
        val system = if (arch == "x86") "SysWOW64" else "System32"
        val incompatible = row.getJSONArray("incompatible").strings().toSet()
        val unresolved = row.getJSONArray("missing").strings().filter {
            it.endsWith(".dll") && it !in incompatible
        }
        val present = if (unresolved.isEmpty()) emptySet() else
            Programs.host(drive.root(c.filesDir), "C:\\Windows\\$system")?.list()?.map { it.lowercase() }?.toSet().orEmpty()
        val absent = unresolved.filterNot { it in present }
        val detail = absent.take(4).joinToString(", ") + if (absent.size > 4) " (+${absent.size - 4})" else ""
        val warning = when {
            arch == "?" -> Look.t("Chưa xác minh được EXE.", "Could not verify the executable.")
            bad.isNotEmpty() -> Look.t("DLL kh\u00f4ng h\u1ee3p l\u1ec7 ho\u1eb7c sai ki\u1ebfn tr\u00fac ($arch) $bad", "Invalid or incompatible DLL ($arch) $bad")
            level > 21 -> Look.t("Cần Java $level. Danh mục chỉ có đến Java 21.", "Java $level required. Only up to Java 21 is available.")
            row.getBoolean("clr") -> Look.t("Engine chưa chạy được .NET. Cần kiểm tra bản runtime.", "The engine cannot run .NET yet. Check the runtime version.")
            row.getString("arch") == "arm64" -> Look.t("Chưa hỗ trợ EXE ARM64", "ARM64 executables are unsupported")
            absent.isNotEmpty() -> Look.t("Chưa tìm thấy DLL bắt buộc ở thư mục game hoặc hệ thống. $detail", "Required DLLs not found in game or system directory. $detail")
            else -> null
        }
        // Delay-load imports are optional until requested. Never prompt for them.
        RuntimeProfiles.record(c, p.exe, row, flags, absent + incompatible, need.map { it.id })
        val warningKey = digest(listOf(drive.slot, flags, row.getString("identity"), row.getString("parent"), row.getString("stamp"),
            arch, bad, level, row.getBoolean("clr"), absent, need.map { it.id + it.version }).joinToString("|"))
        if (!jar) {
            MoiTruong.selectJava(c, java?.let { File(it.home(c, drive), "bin/java.exe") }, drive)
            return Plan(need, Program(p.name, p.exe, p.args, p.cover, p.library, p.folder, p.query, flags, drive.slot), warning, warningKey)
        }
        val own = row.optString("privateJava", "")
        val exe = if (own.lowercase() in listOf("jre", "runtime"))
            File(p.exe.parentFile, own).walkTopDown().maxDepth(4).firstOrNull { it.name.equals("java.exe", true) && it.isFile }
        else null
        val launcher = exe ?: java?.let { File(it.home(c), "bin/java.exe") }
        MoiTruong.selectJava(c, launcher)
        return Plan(need, launcher?.let {
            Program(p.name, it, listOf("-jar", winPath(c, p.exe)) + p.args, p.cover, p.library, driverMask = flags)
        }, warning, warningKey)
    }
}
