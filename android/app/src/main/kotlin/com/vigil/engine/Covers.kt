package com.vigil.engine

import android.content.Context
import android.graphics.Bitmap
import android.graphics.ImageDecoder
import android.util.Base64
import org.json.JSONObject
import java.io.File
import java.io.OutputStream
import java.net.URL
import java.net.URLEncoder
import java.nio.ByteBuffer
import java.security.MessageDigest
import javax.net.ssl.HttpsURLConnection

internal object Covers {
    fun clean(name: String): String {
        if (name.any { it in "@/\\:" } || Regex("\\d{7}").containsMatchIn(name)) return ""
        return name.replace(Regex("\\[[^]]*]|\\([^)]*\\)"), " ")
            .replace(Regex("[^\\p{L}\\p{N}]+"), " ")
            .replace(Regex("(?i)\\b(win32|win64|x86|x64|shipping|launcher|setup|exe|release)\\b"), " ")
            .trim().replace(Regex(" +"), " ").takeIf { it.length in 2..80 }.orEmpty()
    }

    fun decode(source: ImageDecoder.Source, size: Int): Bitmap? = runCatching {
        ImageDecoder.decodeBitmap(source) { decoder, info, _ ->
            val w = info.size.width
            val h = info.size.height
            require(w in 2..8192 && h in 2..8192 && maxOf(w,h) <= minOf(w,h) * 4)
            val side = minOf(w, h, size.coerceIn(2, 384))
            decoder.setTargetSize(w * side / minOf(w,h), h * side / minOf(w,h))
            decoder.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
        }
    }.getOrNull()

    private fun local(p: Program): Sequence<File> = sequence {
        p.cover?.let { yield(it) }
        for (dir in listOf(p.folder, p.exe.parentFile).distinct()) {
            if (dir == null || !dir.isDirectory) continue
            val files = java.nio.file.Files.list(dir.toPath()).use { paths ->
                paths.limit(4096).iterator().asSequence().map { it.toFile() }
                    .filter { it.extension.lowercase() in listOf("png","webp","jpg","jpeg") }
                    .associateBy { it.nameWithoutExtension.lowercase() }
            }
            for (key in listOf("cover","folder","poster","boxart",p.exe.nameWithoutExtension.lowercase(),"header","banner","logo"))
                files[key]?.let { yield(it) }
        }
    }

    private fun cached(c: Context, query: String): File {
        val hash = MessageDigest.getInstance("SHA-256").digest(query.toByteArray())
        return File(File(c.cacheDir, "covers"), Base64.encodeToString(hash, 11))
    }

    fun picture(c: Context, p: Program, size: Int): Bitmap? {
        if (p.library) {
            val art = runCatching {
                (local(p) + cached(c, p.query)).firstNotNullOfOrNull {
                    if (it.isFile && it.length() in 1..(16L shl 20)) decode(ImageDecoder.createSource(it), size) else null
                }
            }.getOrNull()
            if (art != null) return art
        }
        return runCatching {
            Core.Job().request(2, p.exe).getString("png").let {
                decode(ImageDecoder.createSource(ByteBuffer.wrap(Base64.decode(it, Base64.DEFAULT))), size)
            }
        }.getOrNull()
    }

    private fun fetch(url: String, out: OutputStream, limit: Int, job: Core.Job) {
        job.check()
        val conn = URL(url).openConnection() as HttpsURLConnection
        try {
            conn.instanceFollowRedirects = false
            conn.useCaches = false
            conn.connectTimeout = 4000
            conn.readTimeout = 5000
            conn.setRequestProperty("User-Agent", "Vigil PC")
            require(conn.responseCode == 200)
            conn.inputStream.use { input ->
                val buf = ByteArray(16384)
                var left = limit
                while (true) {
                    job.check()
                    val n = input.read(buf)
                    if (n < 0) break
                    left -= n
                    require(left >= 0)
                    out.write(buf, 0, n)
                }
            }
        } finally { conn.disconnect() }
    }

    fun download(c: Context, p: Program, job: Core.Job, downloaded: () -> Unit) {
        val q = p.query
        if (q.isBlank() || q != clean(q) || !Store.prefs(c).getBoolean("covers.online", false)) return
        val target = cached(c, q)
        if (target.isFile && decode(ImageDecoder.createSource(target), 96) != null) return
        if (local(p).any { it.length() in 1..(16L shl 20) && decode(ImageDecoder.createSource(it), 96) != null }) return
        val bytes = java.io.ByteArrayOutputStream()
        fetch("https://store.steampowered.com/api/storesearch/?l=english&cc=US&term=" +
            URLEncoder.encode(q, "UTF-8"), bytes, 262144, job)
        val rows = JSONObject(bytes.toString("UTF-8")).getJSONArray("items")
        val game = (0 until rows.length()).map { rows.getJSONObject(it) }.firstOrNull {
            clean(it.optString("name")).replace(" ", "").equals(q.replace(" ", ""), true)
        } ?: return
        val id = game.getLong("id")
        val dir = target.parentFile!!
        dir.mkdirs()
        val temp = File.createTempFile("art", ".tmp", dir)
        try {
            temp.outputStream().use {
                fetch("https://shared.fastly.steamstatic.com/store_item_assets/steam/apps/$id/library_600x900.jpg", it, 4194304, job)
            }
            require(decode(ImageDecoder.createSource(temp), 96) != null)
            job.check()
            var used = temp.length()
            for (file in dir.listFiles().orEmpty().sortedByDescending { it.lastModified() }) {
                if (file == temp) continue
                used += file.length()
                if (used > 32L shl 20) file.delete()
            }
            if (temp.renameTo(target)) downloaded()
        } finally { temp.delete() }
    }
}
