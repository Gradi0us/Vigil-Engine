package com.vigil.engine

import java.io.*
import java.net.URI
import java.nio.file.Files
import java.util.zip.ZipFile

internal fun checkedUrl(uri: URI, hosts: Collection<String>): URI {
    require(uri.scheme.equals("https", true) && uri.host?.lowercase() in hosts &&
        uri.rawUserInfo == null && uri.port in listOf(-1, 443) && '\\' !in uri.toString())
    return uri
}

internal fun File.sha256() = Core.Job().request(7, this).getString("sha256")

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

internal data class BinaryInfo(val arch: String, val clr: Boolean, val imports: Set<String>, val delayed: Set<String>, val invalidDelay: Boolean)

internal fun binaryInfo(file: File): BinaryInfo? = runCatching {
    val info = Core.Job().request(1, file)
    val imports = info.getJSONArray("imports").strings().map { it.lowercase() }.toSet()
    val arch = if (info.getInt("bits") == 64) "x64" else "x86"
    BinaryInfo(info.optString("arch", arch), info.optBoolean("clr", "mscoree.dll" in imports), imports,
        info.optJSONArray("delayed")?.strings().orEmpty().map { it.lowercase() }.toSet(),
        info.optBoolean("invalidDelayImports"))
}.getOrNull()

internal fun usesGpu(file: File) = binaryInfo(file)?.imports?.any {
    it.startsWith("d3d") && !it.startsWith("d3dcompiler") ||
        it in setOf("dxgi.dll", "vulkan-1.dll", "opengl32.dll", "ddraw.dll", "unityplayer.dll")
} == true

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
