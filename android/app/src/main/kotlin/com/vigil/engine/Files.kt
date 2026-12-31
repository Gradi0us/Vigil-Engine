package com.vigil.engine

import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Environment
import android.provider.DocumentsContract
import android.provider.MediaStore
import java.io.File
import java.io.IOException

/** Cây thư mục chọn bằng trình chọn của Android, và tệp kết quả gửi ra ngoài. */
object Files {
    /** content://com.android.externalstorage.documents/tree/primary:Games -> /storage/emulated/0/Games. Engine cần đường dẫn thật; null nếu là kho trên mạng. */
    fun pathOf(tree: Uri): File? {
        if (tree.authority != "com.android.externalstorage.documents") return null
        val id = if (DocumentsContract.isTreeUri(tree)) DocumentsContract.getTreeDocumentId(tree) else DocumentsContract.getDocumentId(tree)
        val at = id.indexOf(':')
        if (at < 0) return null
        val volume = id.substring(0, at); val rest = id.substring(at + 1)
        if (!volume.matches(Regex("[a-zA-Z0-9_-]+")) || rest.split('/').any { it == ".." || it == "." }) return null
        val base = if (volume == "primary") Environment.getExternalStorageDirectory() else File("/storage/$volume")
        return if (rest.isEmpty()) base else File(base, rest)
    }

    private fun visitTree(c: Context, tree: Uri, tick: () -> Unit, directory: (String) -> Unit = {}, file: (String, Uri) -> Unit) {
        var left = 100000
        fun walk(id: String, dir: String, depth: Int) {
            require(depth <= 48)
            val kids = ArrayList<Triple<String, String, Boolean>>()
            c.contentResolver.query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, id),
                arrayOf(DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_MIME_TYPE), null, null, null)?.use { q ->
                while (q.moveToNext()) {
                    tick()
                    require(--left >= 0 && q.getString(0).length <= 4096 && q.getString(1).length in 1..255)
                    kids.add(Triple(q.getString(0), q.getString(1), q.getString(2) == DocumentsContract.Document.MIME_TYPE_DIR))
                }
            } ?: throw UserFailure(Look.t("Không đọc được thư mục", "Cannot read folder"))
            for ((kid, name, isDir) in kids) {
                if (name.contains('/') || name == "." || name == "..") continue           // tên do bên ngoài đưa: không cho thoát khỏi thư mục đích
                val target = dir + name
                require(target.length <= 1024)
                if (isDir) { directory(target); walk(kid, "$target/", depth + 1); continue }
                file(target, DocumentsContract.buildDocumentUriUsingTree(tree, kid))
            }
        }
        walk(DocumentsContract.getTreeDocumentId(tree), "", 0)
    }

    internal const val AUTO_COPY = 16L shl 20
    internal fun treeExes(c: Context, tree: Uri, job: Core.Job): Pair<List<String>, Boolean> {
        val paths = ArrayList<String>()
        var count = 0
        var only: Uri? = null
        visitTree(c, tree, job::check) { path, uri ->
            count++
            if (path.endsWith(".exe", true)) {
                if (paths.size >= 256) throw UserFailure(Look.t("Chọn thư mục nhỏ hơn", "Choose a smaller folder"))
                paths.add(path)
                only = uri
            }
        }
        // Chỉ tự chép khi có đúng một tệp nhỏ, không có dữ liệu đi kèm.
        val small = if (count == 1 && only != null) c.contentResolver.query(requireNotNull(only),
            arrayOf(DocumentsContract.Document.COLUMN_SIZE), null, null, null)?.use {
            it.moveToFirst() && !it.isNull(0) && it.getLong(0) in 0..AUTO_COPY
        } == true else false
        return paths.sorted() to small
    }

    /** Chép cả cây vào thư mục riêng của app, không cần quyền truy cập mọi tệp. Trả về số tệp. */
    fun copyTree(c: Context, tree: Uri, to: File, tick: () -> Unit = {}, limit: Long = Long.MAX_VALUE, say: (String) -> Unit): Int {
        var files = 0; var bytes = 0L; var told = 0L
        val buffer = ByteArray(65536)
        visitTree(c, tree, tick, { path ->
            val dir = File(to, path)
            if (!dir.isDirectory && !dir.mkdirs()) throw IOException()
        }) { path, uri ->
            val target = File(to, path)
            val parent = requireNotNull(target.parentFile)
            if (!parent.isDirectory && !parent.mkdirs()) throw IOException()
            val name = target.name
            val from = c.contentResolver.openInputStream(uri) ?: throw UserFailure(Look.t("không đọc được $name", "Can't read $name"))
            from.use { i -> target.outputStream().use { o ->
                while (true) {
                    tick()
                    val n = i.read(buffer)
                    if (n < 0) break
                    require(n <= limit - bytes)
                    o.write(buffer, 0, n)
                    bytes += n
                }
            } }
            files++
            val now = System.nanoTime(); if (now - told > 300_000_000) { told = now; say(Look.t("Đang chép: $files tệp, ${bytes shr 20} MB\n$name", "Copying: $files files, ${bytes shr 20} MB\n$name")) }
        }
        return files
    }

    /** Chép tệp kết quả ra Download/Vigil rồi mở bảng chia sẻ. Trả về lỗi, hoặc null nếu xong. */
    fun export(c: Context, f: File): String? {
        val v = ContentValues()
        v.put(MediaStore.MediaColumns.DISPLAY_NAME, f.name)
        v.put(MediaStore.MediaColumns.MIME_TYPE, if (f.name.endsWith(".csv")) "text/csv" else "text/plain")
        v.put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS + "/Vigil")
        try {
            val uri = c.contentResolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v) ?: return Look.t("Máy không cho tạo tệp trong Download", "Can't create a file in Downloads")
            c.contentResolver.openOutputStream(uri)?.use { o -> f.inputStream().use { it.copyTo(o) } } ?: return Look.t("Không ghi được vào Download", "Can't write to Downloads")
            val send = Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_STREAM, uri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
            c.startActivity(Intent.createChooser(send, Look.t("Đã lưu vào Download/Vigil. Gửi luôn?", "Saved to Download/Vigil. Share now?")))
            return null
        } catch (e: IOException) { return Look.t("lỗi ghi tệp", "Can't write the file") }
    }
}
