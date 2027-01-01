package com.vigil.engine

import android.content.Context
import android.util.Log
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.io.RandomAccessFile
import java.nio.file.Files
import java.util.zip.ZipInputStream

/**
 * Gói .NET Framework (Wine Mono) đi kèm app, dùng chung cho mọi ổ C qua biến VIGIL_MONO.
 * App chạy .NET bằng lõi tự viết (VIGIL_CLR=native, xem Store.kt) và chỉ mượn thư viện lớp trong gói này.
 * Gói assets/wine-mono.zip do tools/wine-mono/dung.sh làm ra và không bắt buộc: bản dựng thiếu nó thì mọi hàm ở đây không làm gì.
 */
internal object DotNet {
    private const val ASSET = "wine-mono.zip"
    private const val SPACE = 256L shl 20 // giải nén ra khoảng 96 MB, chừa phần còn lại cho máy
    private val label = Regex("[A-Za-z0-9][A-Za-z0-9._-]{0,79}")
    private val name = Regex("[A-Za-z0-9._, +@{}()\\[\\]/-]{1,300}")
    private var asked = false
    private var version: String? = null

    /** Mục đầu tiên của gói là VERSION, nên hỏi phiên bản chỉ đọc vài byte. null: gói lạ hoặc hỏng. */
    fun versionOf(source: InputStream): String? = ZipInputStream(source).use { zip ->
        if (zip.nextEntry?.name != "VERSION") null
        else String(zip.readBytes(), Charsets.UTF_8).trim().takeIf { label.matches(it) && !it.endsWith(".tmp") }
    }

    /** Nơi bộ chạy nằm sau khi giải nén. Có tên trước cả khi giải nén xong: engine tự chờ khi thấy thư mục ".tmp" bên cạnh. */
    @Synchronized fun dir(c: Context): File? {
        if (!asked) {
            version = try { versionOf(c.assets.open(ASSET)) } catch (_: IOException) { null }
            asked = true
        }
        return version?.let { File(File(c.filesDir, "dotnet"), it) }
    }

    /** Gọi lúc mở app. Đã giải nén đúng bản thì không tạo luồng nào. */
    fun start(c: Context) {
        val to = dir(c) ?: return
        if (to.isDirectory) return
        Thread({
            try {
                // Trang chính và màn hình nền là hai tiến trình: chỉ một bên giải nén.
                RandomAccessFile(File(c.filesDir, "dotnet.lock"), "rw").use { f ->
                    f.channel.lock().use { if (!to.isDirectory) unpack(c.assets.open(ASSET), to) }
                }
            } catch (e: Exception) { Log.w("Vigil", "Cannot unpack the .NET runtime", e) }
        }, "vigil-dotnet").start()
    }

    /** Giải nén vào "<to>.tmp" rồi đổi tên: có thư mục đích nghĩa là đã đủ tệp. Xong mới xóa bản cũ. */
    fun unpack(source: InputStream, to: File, space: Long = SPACE) {
        source.use {
            val base = requireNotNull(to.parentFile)
            if (!base.isDirectory && !base.mkdirs()) throw IOException("Cannot create " + base.name)
            val tmp = File(base, to.name + ".tmp")
            base.listFiles().orEmpty().filter { it.name.endsWith(".tmp") }.forEach { erase(it) } // lần trước bị ngắt giữa chừng
            if (base.usableSpace < space) throw IOException("Not enough free space")
            if (!tmp.mkdir()) throw IOException("Cannot create " + tmp.name)
            try {
                val zip = ZipInputStream(source.buffered(1 shl 16))
                val buffer = ByteArray(1 shl 16)
                var links: String? = null
                while (true) {
                    val entry = zip.nextEntry ?: break
                    if (entry.isDirectory) continue
                    if (entry.name == "LINKS") { links = String(zip.readBytes(), Charsets.UTF_8); continue }
                    val file = inside(tmp, entry.name)
                    file.outputStream().use { out ->
                        while (true) { val n = zip.read(buffer); if (n < 0) break; out.write(buffer, 0, n) }
                        out.fd.sync() // đổi tên thư mục không bảo đảm nội dung đã xuống đĩa khi mất điện
                    }
                }
                // LINKS là mục cuối: thiếu nó là gói bị cắt
                for (row in (links ?: throw IOException("Truncated package")).lines()) {
                    if (row.isEmpty()) continue
                    val at = inside(tmp, row.substringBefore('\t'))
                    val target = inside(tmp, row.substringAfter('\t', ""))
                    if (!target.isFile) throw IOException("Broken link in package")
                    Files.createSymbolicLink(at.toPath(), requireNotNull(at.parentFile).toPath().relativize(target.toPath()))
                }
                if (!tmp.renameTo(to)) throw IOException("Cannot move " + tmp.name)
            } finally { erase(tmp) }
            base.listFiles().orEmpty().filter { it.name != to.name }.forEach { erase(it) }
        }
    }

    private fun inside(root: File, path: String): File {
        if (!name.matches(path) || path.split('/').any { it.isEmpty() || it == "." || it == ".." }) throw IOException("Bad name in package")
        val file = File(root, path)
        val parent = requireNotNull(file.parentFile)
        if (!parent.isDirectory && !parent.mkdirs()) throw IOException("Cannot create " + parent.name)
        return file
    }

    // walk không theo liên kết tượng trưng.
    private fun erase(dir: File) {
        if (!Files.exists(dir.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)) return
        Files.walk(dir.toPath()).use { paths -> paths.sorted(Comparator.reverseOrder()).forEach { Files.delete(it) } }
    }
}
