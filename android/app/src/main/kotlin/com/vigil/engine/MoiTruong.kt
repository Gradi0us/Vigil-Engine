package com.vigil.engine

import android.content.Context
import org.json.JSONObject
import org.json.JSONArray
import java.io.*
import java.net.URI
import java.nio.file.Files
import java.time.Instant
import java.util.concurrent.CancellationException
import javax.net.ssl.HttpsURLConnection

internal fun JSONArray.strings() = List(length()) { getString(it) }
internal fun winPath(c: Context, file: File, drive: GameDrive = GameDrive(0)): String {
    val root = if (drive.slot == 0) Store.root(c) else drive.root(c.filesDir)
    return (if (file.startsWith(root)) "C:/" + file.relativeTo(root).path else "Z:" + file.path).replace('/', '\\')
}

internal class Component(val data: JSONObject) {
    val id = data.getString("id")
    val arch = data.getString("arch")
    val version = data.getString("version")
    val title = data.getString("name") + " $version · $arch"
    val kind = data.getString("kind")
    val zip get() = kind == "zip"
    val url = data.getString("url")
    val size = data.getLong("size")
    val digest = if (data.isNull("sha256")) null else data.getString("sha256")
    val hosts = data.getJSONArray("hosts").strings()
    val rules = data.getJSONArray("detect").strings()
    fun home(c: Context, drive: GameDrive = GameDrive(0)) = File(drive.root(c.filesDir), rules.first().substringBefore("/bin/"))
    fun detected(c: Context, drive: GameDrive = GameDrive(0)): Boolean = rules.all { path ->
        fun find(p: String) = Programs.host(drive.root(c.filesDir), "C:\\" + p.replace('/', '\\'))
        if ('*' in path) find(path.substringBefore("/8.*"))?.listFiles()?.any {
            it.name.startsWith("8.") && File(it, path.substringAfter("*/")).isFile
        } == true else find(path)?.let { it.isFile && it.length() > 0 } == true
    }
    fun state() = when (data.getString("trang_thai")) {
        "chay_duoc" -> Look.t("Chạy được", "Works")
        "chua_chay" -> Look.t("Engine chưa chạy được", "Unsupported by the engine")
        else -> Look.t("Chưa thử", "Untested")
    }
}

internal object MoiTruong {
    @Volatile var env: Map<String, String> = emptyMap()
        private set

    fun selectJava(c: Context, java: File?, drive: GameDrive = GameDrive(0)) {
        val home = java?.parentFile?.parentFile?.let { winPath(c, it, drive) }
        env = if (home == null) emptyMap() else mapOf("VGENV_JAVA_HOME" to home,
            "VGENV_PATH" to "$home\\bin;C:\\Windows\\system32;C:\\Windows")
        for (key in listOf("VGENV_JAVA_HOME", "VGENV_PATH")) {
            val value = env[key]
            if (value == null) android.system.Os.unsetenv(key) else android.system.Os.setenv(key, value, true)
        }
    }
    fun catalog(c: Context): List<Component> {
        val rows = JSONArray(c.assets.open("moi-truong.json").bufferedReader().use { it.readText() })
        return List(rows.length()) { Component(rows.getJSONObject(it)) }
    }

    @Synchronized fun <T> locked(c: Context, name: String, body: () -> T): T =
        RandomAccessFile(File(c.filesDir, "$name.lock"), "rw").use { f ->
            f.channel.lock().use { body() }
        }

    private fun ledger(c: Context, drive: GameDrive = GameDrive(0)) = drive.ledger(c.filesDir)
    fun records(c: Context, drive: GameDrive = GameDrive(0)) = locked(c, "ledger") { recover(ledger(c, drive), { JSONObject() }) { JSONObject(it) } }

    private fun record(c: Context, p: Component, hash: String?, result: String, code: Int?, token: String? = null, tree: String? = null, drive: GameDrive = GameDrive(0)) =
        locked(c, "ledger") {
            val rows = recover(ledger(c, drive), { JSONObject() }) { JSONObject(it) }
            val row = JSONObject().put("id", p.id).put("version", p.version).put("arch", p.arch)
                .put("source", p.url).put("sha256", hash ?: JSONObject.NULL).put("date", Instant.now().toString())
                .put("location", if (p.zip) winPath(c, p.home(c, drive), drive) else p.rules.joinToString(", "))
                .put("result", result).put("exit", code ?: JSONObject.NULL).put("owner", token).put("tree", tree)
            ledger(c, drive).atomicWrite(rows.put(p.id, row).toString(2))
        }

    fun owned(c: Context, p: Component, row: JSONObject?, drive: GameDrive = GameDrive(0)): Boolean {
        if (!p.zip || row == null || row.optString("result") != "installed") return false
        val dir = p.home(c, drive)
        val tag = File(dir, ".vigil-owner")
        try { PrivatePath.resolve(c.filesDir, dir.relativeTo(c.filesDir.canonicalFile).invariantSeparatorsPath) }
        catch (_: SecurityException) { return false }
        return row.optString("location") == winPath(c, dir, drive) &&
            tag.isFile && tag.length() == 36L && tag.readText() == row.optString("owner")
    }

    private fun exclusive(c: Context, body: () -> Unit) {
        RandomAccessFile(File(c.filesDir, "runtime.lock"), "rw").use { f ->
            val lock = try { f.channel.tryLock() } catch (_: java.nio.channels.OverlappingFileLockException) { null }
            (lock ?: throw UserFailure(Look.t("Đang xử lý gói khác", "Another package is in progress"))).use { body() }
        }
    }

    fun remove(c: Context, p: Component, drive: GameDrive = GameDrive(0)) = exclusive(c) {
        val row = checkNotNull(records(c, drive).optJSONObject(p.id))
        check(owned(c, p, row, drive))
        val dir = p.home(c, drive)
        val trash = File(dir.parentFile, ".remove-" + java.util.UUID.randomUUID())
        check(dir.renameTo(trash))
        try {
            if (treeHash(trash) != row.getString("tree")) throw UserFailure(
                Look.t("Thư mục đã thay đổi. Giữ lại để tránh mất tệp.", "The folder changed. Kept it to protect your files.")
            )
        } catch (e: Exception) {
            check(trash.renameTo(dir))
            throw e
        }
        erase(trash)
        record(c, p, row.getString("sha256"), "removed", null, drive = drive)
    }

    // Chỉ gỡ khi toàn bộ cây tệp vẫn giống lúc giải nén.
    private fun treeHash(dir: File): String {
        val digest = java.security.MessageDigest.getInstance("SHA-256")
        Files.walk(dir.toPath()).use { paths ->
            paths.sorted().forEach { path ->
                require(!Files.isSymbolicLink(path))
                val name = dir.toPath().relativize(path).toString()
                digest.update(name.toByteArray())
                digest.update(0.toByte())
                if (!Files.isDirectory(path)) {
                    require(Files.isRegularFile(path))
                    digest.update(path.toFile().sha256().toByteArray())
                }
                digest.update(0.toByte())
            }
        }
        return digest.digest().joinToString("") { "%02x".format(it) }
    }

    private fun erase(dir: File) {
        // walk không theo liên kết tượng trưng.
        Files.walk(dir.toPath()).use { paths -> paths.sorted(Comparator.reverseOrder()).forEach { Files.delete(it) } }
    }

    class Job {
        @Volatile var cancel = false
        @Volatile var running = false
        private fun tick() { if (cancel) throw CancellationException() }
        private fun space(dir: File, bytes: Long) {
            if (!(dir.usableSpace > bytes + (16L shl 20))) throw UserFailure(Look.t("Không đủ chỗ trống", "Not enough free space"))
        }

        private fun download(p: Component, file: File, progress: (String) -> Unit) {
            val tag = File(file.path + ".etag")
            val etag = if (tag.exists()) tag.readText() else ""
            val offset = if (p.digest != null || etag.startsWith("\"")) file.length() else 0L
            var uri = URI(p.url)
            repeat(9) {
                tick()
                val conn = checkedUrl(uri, p.hosts).toURL().openConnection() as HttpsURLConnection
                try {
                    conn.instanceFollowRedirects = false
                    conn.connectTimeout = 15000
                    conn.readTimeout = 15000
                    conn.setRequestProperty("Accept-Encoding", "identity")
                    if (offset > 0) {
                        conn.setRequestProperty("Range", "bytes=$offset-")
                        if (etag.isNotEmpty()) conn.setRequestProperty("If-Range", etag)
                    }
                    val status = conn.responseCode
                    if (status in listOf(301, 302, 303, 307, 308)) {
                        uri = uri.resolve(requireNotNull(conn.getHeaderField("Location")))
                        return@repeat
                    }
                    if (status == 416) {
                        file.delete(); tag.delete()
                        throw UserFailure(Look.t("Bấm Cài để tải lại", "Tap Install to restart"))
                    }
                    check(status == 200 || status == 206) { "HTTP $status" }
                    var done = if (status == 206) offset else 0L
                    val total = if (status == 206) {
                        val range = conn.getHeaderField("Content-Range").orEmpty()
                        require(range.startsWith("bytes $offset-"))
                        range.substringAfter('/').toLong()
                    } else conn.contentLengthLong
                    space(file.parentFile!!, (if (total > 0) total else p.size) - done + p.size * 3)
                    FileOutputStream(file, done > 0).use { out ->
                        if (status == 200) tag.atomicWrite(conn.getHeaderField("ETag").orEmpty())
                        conn.inputStream.use { src ->
                            val buf = ByteArray(65536)
                            var last = 0L
                            while (true) {
                                tick()
                                val n = src.read(buf)
                                if (n < 0) break
                                done += n
                                require(done <= maxOf(p.size * 3, 128L shl 20))
                                out.write(buf, 0, n)
                                if (System.nanoTime() - last > 200_000_000) {
                                    progress(if (total > 0) "${100 * done / total}%" else "${done / 1024} KiB")
                                    last = System.nanoTime()
                                }
                            }
                        }
                    }
                    check(done > 0 && (total < 0 || done == total))
                    tag.delete()
                    return
                } finally { conn.disconnect() }
            }
            throw UserFailure(Look.t("Quá nhiều chuyển hướng", "Too many redirects"))
        }

        fun install(c: Context, p: Component, drive: GameDrive = GameDrive(0), progress: (String) -> Unit) = exclusive(c) {
            if (p.detected(c, drive)) return@exclusive
            val file = File(c.filesDir, p.id + "-" + (p.digest ?: "latest") + ".part")
            var code: Int? = null
            var hash: String? = null
            var token: String? = null
            var tree: String? = null
            var temp: File? = null
            var complete = false
            try {
                progress(Look.t("Đang tải…", "Downloading…"))
                download(p, file, progress)
                complete = true
                hash = file.sha256()
                if (!(p.digest == null || hash == p.digest)) throw UserFailure(Look.t("SHA-256 không khớp", "SHA-256 mismatch"))
                tick()
                val parent = if (p.zip) p.home(c, drive).parentFile!! else c.filesDir
                if (p.zip) PrivatePath.resolve(c.filesDir, p.home(c, drive).relativeTo(c.filesDir.canonicalFile).invariantSeparatorsPath)
                parent.mkdirs()
                val dir = Files.createTempDirectory(parent.toPath(), ".install-").toFile()
                temp = dir
                progress(Look.t("Đang cài…", "Installing…"))
                if (p.zip || p.data.has("archive")) unpack(file, dir, ::tick)
                tick()
                running = true
                progress(Look.t("Đang hoàn tất cài đặt…", "Finishing setup…"))
                if (p.zip) {
                    val src = dir.listFiles()!!.single()
                    require(File(src, "bin/java.exe").length() > 0 && !p.home(c, drive).exists())
                    token = java.util.UUID.randomUUID().toString()
                    File(src, ".vigil-owner").writeText(token)
                    tree = treeHash(src)
                    check(src.renameTo(p.home(c, drive)))
                } else {
                    val exe = if (p.data.has("archive")) dir.listFiles()!!.single {
                        it.name.equals(p.data.getString("archive"), true)
                    } else File(dir, "package." + p.kind).also { check(file.renameTo(it)) }
                    fun run(f: File, key: String) {
                        val args = p.data.getJSONArray(key).strings().map { it.replace("{dir}", winPath(c, dir, drive)) }
                        val result = Runner.exe(c, f, args, emptyMap(), 600, drive)
                        code = result.code
                        if (!(result.ok)) throw UserFailure(Look.t("Bộ cài dừng, mã ", "Installer stopped, code ") + code)
                    }
                    run(exe, "args")
                    if (p.data.has("setup")) run(dir.listFiles()!!.single {
                        it.name.equals(p.data.getString("setup"), true)
                    }, "setupArgs")
                }
                if (!(p.detected(c, drive))) throw UserFailure(Look.t("Không tìm thấy tệp sau khi cài", "Expected files missing after setup"))
                record(c, p, hash, "installed", code, token, tree, drive)
            } catch (e: Exception) {
                record(c, p, hash, if (e is CancellationException) "cancelled" else "failed", code, drive = drive)
                throw e
            } finally {
                if (complete) file.delete()
                temp?.let { erase(it) }
            }
        }
    }
}
