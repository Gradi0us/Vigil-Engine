package com.vigil.engine

import android.content.Context
import android.net.Uri
import android.os.ParcelFileDescriptor
import java.io.File
import java.io.InputStream
import java.io.OutputStream
import java.nio.file.Files as Nio
import java.util.UUID
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

internal object Saves {
    val folders = listOf("Saved Games", "Documents", "AppData/Roaming", "AppData/LocalLow", "AppData/Local")
    private const val LIMIT = 2L shl 30
    private const val END = "VigilPC/1"
    private fun transfer(input: InputStream, output: OutputStream, left: Long, job: Core.Job): Long {
        val data = ByteArray(65536)
        var n = 0L
        while (true) {
            job.check()
            val count = input.read(data)
            if (count < 0) return n
            n += count
            require(n <= left)
            output.write(data, 0, count)
        }
    }

    internal fun pack(dir: File, output: OutputStream, job: Core.Job) {
        var left = LIMIT
        var count = 0
        ZipOutputStream(output.buffered()).use { zip ->
            Nio.walk(dir.toPath(), 49).use { stream ->
                for (path in stream.iterator()) {
                    job.check()
                    require(!Nio.isSymbolicLink(path))
                    if (Nio.isDirectory(path)) continue
                    val name = path.toFile().relativeTo(dir).invariantSeparatorsPath
                    require(Nio.isRegularFile(path) && ++count <= 20000 && valid(name))
                    zip.putNextEntry(ZipEntry("save/$name"))
                    path.toFile().inputStream().use { left -= transfer(it, zip, left, job) }
                    zip.closeEntry()
                }
            }
            require(count > 0)
            zip.putNextEntry(ZipEntry(END))
            zip.write(count.toString().toByteArray())
            zip.closeEntry()
        }
    }

    private fun valid(name: String) = name.length in 1..1024 && name.none { it in "\\:\u0000" } &&
        name.split('/').let { it.size <= 48 && it.none { part -> part in listOf("", ".", "..") } }

    internal fun extract(input: InputStream, stage: File, job: Core.Job) {
        var left = minOf(LIMIT, stage.usableSpace - (32L shl 20))
        var count = 0
        ZipInputStream(input.buffered()).use { zip ->
            while (true) {
                job.check()
                val entry = requireNotNull(zip.nextEntry)
                if (entry.name == END) {
                    val marker = java.io.ByteArrayOutputStream()
                    transfer(zip, marker, 8, job)
                    require(count > 0 && marker.toString("UTF-8") == count.toString() && zip.nextEntry == null)
                    break
                }
                val name = entry.name.removePrefix("save/")
                require(name != entry.name && valid(name) && ++count <= 20000)
                val dest = File(stage, name)
                require(dest.canonicalPath.startsWith(stage.canonicalPath + File.separator))
                dest.parentFile!!.mkdirs()
                check(dest.createNewFile())
                dest.outputStream().use { left -= transfer(zip, it, left, job) }
            }
        }
    }

    fun run(c: Context, uri: Uri, index: Int, importing: Boolean, job: Core.Job): File? {
        val root = Store.root(c)
        val dir = File(root, "Users/vigil/" + folders[index])
        require(dir.absoluteFile == dir.canonicalFile)
        val resolver = c.contentResolver
        if (!importing) {
            require(dir.isDirectory)
            requireNotNull(resolver.openFileDescriptor(uri, "wt")).use { fd ->
                if (job.request(5, dir, fd.fd) == null)
                    pack(dir, ParcelFileDescriptor.AutoCloseOutputStream(ParcelFileDescriptor.dup(fd.fileDescriptor)), job)
            }
            return null
        }
        val stage = Nio.createTempDirectory(c.filesDir.toPath(), "restore-").toFile()
        val backup = File(c.filesDir, "backups/" + Store.stamp() + "-" + UUID.randomUUID() + "/" + folders[index])
        try {
            requireNotNull(resolver.openFileDescriptor(uri, "r")).use { fd ->
                if (job.request(6, stage, fd.fd) == null)
                    extract(ParcelFileDescriptor.AutoCloseInputStream(ParcelFileDescriptor.dup(fd.fileDescriptor)), stage, job)
            }
            job.check()
            require(dir.absoluteFile == dir.canonicalFile)
            var entries = 0
            var total = 0L
            Nio.walk(stage.toPath(), 49).use { paths ->
                for (path in paths.iterator()) {
                    job.check()
                    require(!Nio.isSymbolicLink(path))
                    if (Nio.isDirectory(path)) continue
                    require(Nio.isRegularFile(path) && ++entries <= 20000 &&
                        valid(path.toFile().relativeTo(stage).invariantSeparatorsPath))
                    total += Nio.size(path)
                    require(total <= LIMIT)
                }
            }
            require(entries > 0)
            // Không nhận huỷ giữa hai lần đổi tên.
            job.check()
            dir.parentFile!!.mkdirs()
            val had = dir.exists()
            if (had) {
                check(backup.parentFile!!.mkdirs())
                check(dir.renameTo(backup))
            }
            if (!stage.renameTo(dir)) {
                if (had) check(backup.renameTo(dir)) { backup.path }
                throw java.io.IOException(dir.path)
            }
            return if (had) backup else null
        } finally { stage.deleteRecursively() }
    }
}
