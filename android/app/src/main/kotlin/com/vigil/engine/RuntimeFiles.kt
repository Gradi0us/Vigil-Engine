package com.vigil.engine

import java.io.*
import java.net.URI
import java.nio.file.Files
import java.security.MessageDigest
import java.util.zip.ZipFile

internal fun checkedUrl(uri: URI, hosts: Collection<String>): URI {
    require(uri.scheme.equals("https", true) && uri.host?.lowercase() in hosts &&
        uri.rawUserInfo == null && uri.port in listOf(-1, 443) && '\\' !in uri.toString())
    return uri
}

internal fun File.sha256(tick: () -> Unit = {}): String {
    tick()
    runCatching { Core.Job().request(7, this)?.getString("sha256") }.getOrNull()
        ?.takeIf { it.matches(Regex("[0-9a-fA-F]{64}")) }?.let { tick(); return it.lowercase() }
    val digest = MessageDigest.getInstance("SHA-256")
    inputStream().use { src ->
        val buf = ByteArray(65536)
        while (true) {
            tick()
            val n = src.read(buf)
            if (n < 0) break
            digest.update(buf, 0, n)
        }
    }
    return digest.digest().joinToString("") { "%02x".format(it) }
}

// Thư mục mới, chỉ tạo tệp thường. Không phục hồi liên kết trong ZIP.
internal fun unpack(zip: File, dir: File, tick: () -> Unit = {}) {
    var left = minOf(512L shl 20, dir.usableSpace - (16L shl 20))
    ZipFile(zip).use { z ->
        require(z.size() in 1..30000)
        for (entry in z.entries()) {
            tick()
            val name = entry.name.replace('\\', '/').removeSuffix("/")
            require(':' !in name && name.split('/').none { it in listOf("", ".", "..") })
            val file = File(dir, name)
            require(file.canonicalPath.startsWith(dir.canonicalPath + File.separator))
            if (entry.isDirectory) { file.mkdirs(); continue }
            file.parentFile!!.mkdirs()
            check(file.createNewFile())
            z.getInputStream(entry).use { src ->
                file.outputStream().use { out ->
                    val buf = ByteArray(65536)
                    while (true) {
                        tick()
                        val n = src.read(buf)
                        if (n < 0) break
                        left -= n
                        require(left >= 0)
                        out.write(buf, 0, n)
                    }
                }
            }
        }
    }
}

internal fun File.atomicWrite(body: String) {
    val tmp = File.createTempFile("env", ".tmp", parentFile)
    try {
        tmp.outputStream().use { it.write(body.toByteArray()); it.fd.sync() }
        Files.move(tmp.toPath(), toPath(), java.nio.file.StandardCopyOption.ATOMIC_MOVE,
            java.nio.file.StandardCopyOption.REPLACE_EXISTING)
    } finally { tmp.delete() }
}

internal fun <T> recover(file: File, empty: () -> T, parse: (String) -> T): T {
    if (!file.exists()) return empty()
    val body = file.readText()
    return try { parse(body) } catch (_: Exception) {
        val backup = File(file.parentFile, file.name + ".bad-" + java.util.UUID.randomUUID())
        check(file.renameTo(backup))
        file.atomicWrite("{}")
        empty()
    }
}

internal data class BinaryInfo(val arch: String, val clr: Boolean, val imports: Set<String>)

internal fun binaryInfo(file: File): BinaryInfo? = runCatching {
    runCatching { Core.Job().request(1, file) }.getOrNull()?.let { info ->
        if (info.has("clr") && info.has("arch") && info.has("imports"))
            return BinaryInfo(info.getString("arch"), info.getBoolean("clr"), info.getJSONArray("imports").strings().toSet())
    }
    RandomAccessFile(file, "r").use { f ->
        fun word(at: Long): Int { f.seek(at); return java.lang.Short.reverseBytes(f.readShort()).toInt() and 65535 }
        fun num(at: Long): Long { f.seek(at); return Integer.reverseBytes(f.readInt()).toLong() and 0xffffffffL }
        require(word(0) == 0x5a4d)
        val pe = num(60)
        require(num(pe) == 0x4550L)
        val arch = when (word(pe + 4)) {
            0x14c -> "x86"
            0x8664 -> "x64"
            0xaa64 -> "arm64"
            else -> return null
        }
        val opt = pe + 24
        val dirs = opt + when (word(opt)) { 0x10b -> 96; 0x20b -> 112; else -> return null }
        val end = opt + word(pe + 20)
        val count = num(dirs - 4)
        val base = num(opt + 28)
        val sections = List(word(pe + 6).also { require(it in 1..96) }) {
            val p = end + 40L * it
            Triple(num(p + 12), num(p + 16), num(p + 20))
        }
        fun offset(rva: Long): Long? {
            if (rva == 0L) return null
            val (start, _, raw) = sections.firstOrNull { rva - it.first in 0 until it.second } ?: return null
            return raw + rva - start
        }
        fun table(index: Int): Long? {
            val p = dirs + index * 8
            return if (index < count && p + 8 <= end) offset(num(p)) else null
        }
        val imports = sortedSetOf<String>()
        for (delay in listOf(false, true)) {
            var pos = table(if (delay) 13 else 1) ?: continue
            for (i in 0 until 4096) {
                var rva = num(pos + if (delay) 4 else 12)
                if (rva == 0L) break
                if (delay && num(pos) and 1L == 0L) rva -= base
                pos += if (delay) 32 else 20
                f.seek(offset(rva) ?: continue)
                val name = StringBuilder()
                while (name.length < 260) {
                    val ch = f.read()
                    if (ch == 0 && name.isNotEmpty()) imports.add(name.toString().lowercase())
                    if (ch !in 32..126) break
                    name.append(ch.toChar())
                }
            }
        }
        BinaryInfo(arch, table(14) != null, imports)
    }
}.getOrNull()

internal fun javaLevel(file: File): Int = ZipFile(file).use { z ->
    var highest = 0
    for (entry in z.entries()) if (entry.name.endsWith(".class")) {
        DataInputStream(z.getInputStream(entry)).use {
            if (it.readInt() == 0xcafebabe.toInt()) {
                it.readUnsignedShort()
                highest = maxOf(highest, it.readUnsignedShort())
            }
        }
    }
    when {
        highest <= 52 -> 8
        highest <= 61 -> 17
        highest <= 65 -> 21
        else -> highest - 44
    }
}
