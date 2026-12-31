package com.vigil.engine

import android.app.Activity
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.provider.OpenableColumns
import android.text.InputFilter
import android.text.format.Formatter
import android.widget.*
import com.vigil.engine.Look.t
import java.io.File
import java.util.concurrent.CancellationException
import kotlin.concurrent.thread

internal class LibraryUi(
    private val a: Activity,
    private val loadCover: (Program) -> Unit,
    private val refresh: () -> Unit
) {
    private companion object {
        const val TREE = 40
        const val EXE = 41
        const val EXPORT = 42
        const val IMPORT = 43
    }
    private var folder = 0
    private var saveDrive = GameDrive(0)
    private var changing: Program? = null
    private var job: Core.Job? = null
    private var progress: GlassDialog? = null
    private fun dialog() = GlassDialog(a)
    private fun tell(msg: String) = Toast.makeText(a, msg, Toast.LENGTH_LONG).show()
    private val cancel get() = t("Huỷ", "Cancel")

    fun save(out: Bundle) {
        out.putInt("saveFolder", folder)
        out.putInt("saveDrive", saveDrive.slot)
        changing?.let {
            out.putString("changing", it.exe.path)
            out.putString("title", it.name)
            out.putStringArray("arguments", it.args.toTypedArray())
        }
    }
    fun restore(state: Bundle?) {
        folder = state?.getInt("saveFolder") ?: 0
        saveDrive = GameDrive(state?.getInt("saveDrive") ?: 0)
        state?.getString("changing")?.let {
            changing = Program(state.getString("title").orEmpty(), File(it), state.getStringArray("arguments").orEmpty().toList())
        }
    }
    fun destroy() { job?.stop(); progress?.dismiss() }

    private fun <T> work(label: String, action: (Core.Job) -> T, done: (T) -> Unit) {
        if (job != null) return tell(t("Đang bận, thử lại sau", "Busy, please try again"))
        val task = Core.Job()
        job = task
        val box = dialog().setMessage(label).setCancelable(false).setNegativeButton(cancel, null).show()
        progress = box
        box.getButton(android.content.DialogInterface.BUTTON_NEGATIVE).setOnClickListener {
            task.stop()
            it.isEnabled = false
            box.setMessage(t("Đang huỷ…", "Cancelling…"))
        }
        thread(name = "vigil-library") {
            val result = runCatching { action(task) }
            a.runOnUiThread {
                job = null
                progress = null
                if (!a.isDestroyed && !a.isFinishing) {
                    box.dismiss()
                    result.fold(done) {
                        if (it !is CancellationException) dialog().setMessage(it.userText())
                            .setPositiveButton("OK", null).show()
                    }
                }
            }
        }
    }

    fun welcome() {
        val prefs = Store.prefs(a)
        if (prefs.getBoolean("intro.pc", false)) return
        val online = Switch(a).apply {
            setTextColor(Look.TEXT)
            switchPadding = (12 * resources.displayMetrics.density).toInt()
            text = t("Tải ảnh bìa qua mạng\nChỉ gửi tên game đã lọc đến Steam.",
                "Download covers online\nOnly the cleaned game title is sent to Steam.")
            isChecked = prefs.getBoolean("covers.online", true)
        }
        fun finish() { prefs.edit().putBoolean("covers.online", online.isChecked).putBoolean("intro.pc", true).apply() }
        dialog().setTitle("Vigil PC").setView(online).setMessage(t(
            "1. Mở Kho game trên thanh dưới.\n2. Thêm thư mục game hoặc chọn EXE từ máy hay USB.\n3. Chạm để chơi, nhấn giữ để sửa. Sao lưu save trong Cài đặt → Lưu trữ.",
            "1. Open Game library in the dock.\n2. Add a game folder or select an EXE from your phone or USB drive.\n3. Tap to play, hold to edit. Back up saves in Settings → Storage."))
            .setNegativeButton(t("Bỏ qua", "Skip")) { _, _ -> finish() }
            .setPositiveButton(t("Mở kho game", "Open library")) { _, _ -> finish(); refresh() }
            .setOnCancelListener { finish() }.show()
    }

    private fun pick(code: Int) {
        val intent = when (code) {
            TREE -> Intent(Intent.ACTION_OPEN_DOCUMENT_TREE)
            EXPORT -> Intent(Intent.ACTION_CREATE_DOCUMENT).setType("application/octet-stream")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_TITLE,
                    "PC" + saveDrive.slot + "-" + Saves.folders[folder].substringAfterLast('/') + "-" + Store.stamp() + ".vsave")
            else -> Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
        }
        try { a.startActivityForResult(intent, code) }
        catch (_: android.content.ActivityNotFoundException) { tell(t("Thiếu trình chọn tệp", "No document picker available")) }
    }

    fun storage(importing: Boolean) {
        val drives = GameDrive.SLOTS.map { GameDrive(it) }
        dialog().setTitle(t("Chọn môi trường lưu game", "Choose the PC for saves"))
            .setItems(drives.map { it.title() }.toTypedArray()) { _, index ->
                saveDrive = drives[index]
                chooseFolder(importing)
            }.show()
    }

    private fun chooseFolder(importing: Boolean) {
        dialog().setTitle(t("Thư mục trong C:\\Users\\vigil", "Folder in C:\\Users\\vigil"))
            .setItems(Saves.folders.toTypedArray()) { _, pos ->
                folder = pos
                if (!importing) pick(EXPORT)
                else dialog().setTitle(saveDrive.title() + " · " + Saves.folders[pos]).setMessage(t(
                    "Đóng game trước khi nhập. Toàn bộ thư mục này sẽ được thay bằng nội dung gói. Bản cũ được giữ cạnh thư mục đích (.bak-…).",
                    "Close games first. The archive replaces this entire folder. The previous folder is kept beside the destination (.bak-…)."))
                    .setPositiveButton(t("Chọn .vsave", "Select .vsave")) { _, _ -> pick(IMPORT) }
                    .setNegativeButton(cancel, null).show()
            }.show()
    }

    fun add(old: Program? = null) {
        changing = old
        dialog().setTitle(t("Thêm game · Máy hoặc OTG", "Add game · Phone or OTG"))
            .setItems(arrayOf(t("Thư mục game", "Game folder"), t("Tệp EXE", "EXE file"),
                t("Cấp quyền chạy tại chỗ", "Allow running in place"))) { _, i ->
                if (i < 2) pick(if (i == 0) TREE else EXE)
                else if (android.os.Build.VERSION.SDK_INT >= 30) {
                    val intent = Intent(android.provider.Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + a.packageName))
                    try { a.startActivity(intent) } catch (_: android.content.ActivityNotFoundException) {
                        a.startActivity(Intent(android.provider.Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION))
                    }
                } else a.requestPermissions(arrayOf(android.Manifest.permission.WRITE_EXTERNAL_STORAGE), 44)
            }.show()
    }

    fun result(code: Int, uri: Uri) {
        if (code == IMPORT || code == EXPORT) {
            val index = folder
            val drive = saveDrive
            work(t("Đang xử lý save…", "Processing saves…"), { task ->
                if (!((a as? DesktopActivity)?.deskIdle() == true && a.getSystemService(android.app.ActivityManager::class.java)
                    .runningAppProcesses.orEmpty().none { it.processName == a.packageName + ":engine" })) throw UserFailure(t("Hãy đóng game trước", "Close running games first"))
                Saves.run(a, uri, index, code == IMPORT, task, drive)?.relativeTo(drive.path(a.filesDir))
            }) { backup ->
                tell(if (backup != null) t("Bản cũ tại C:/", "Previous saves at C:/") + backup
                    else t("Đã hoàn tất", "Done"))
            }
            return
        }
        if (code != TREE && code != EXE) return
        val old = changing
        changing = null
        val direct = runCatching { Files.pathOf(uri) }.getOrNull()
        val fullAccess = android.os.Build.VERSION.SDK_INT < 30 || android.os.Environment.isExternalStorageManager()
        if (direct != null && direct.canRead() && (if (code == TREE) fullAccess && direct.isDirectory else direct.isFile)) {
            select(direct, old)
        } else if (code == TREE) {
            work(t("Đang tìm EXE…", "Finding EXEs…"), { Files.treeExes(a, uri, it) }) { (paths, small) ->
                choosePath(paths) { path ->
                    if (small) copy(uri, old, path, true) else askCopy(uri, old, path)
                }
            }
        } else askCopy(uri, old, null)
    }

    private fun choosePath(paths: List<String>, pick: (String) -> Unit) {
        when (paths.size) {
            0 -> dialog().setMessage(t("Không tìm thấy EXE trong thư mục đã chọn.", "No EXE found in the selected folder."))
                .setPositiveButton("OK", null).show()
            1 -> pick(paths.first())
            else -> dialog().setTitle(t("Chọn EXE chính", "Choose main EXE"))
                .setItems(paths.toTypedArray()) { _, i -> pick(paths[i]) }.show()
        }
    }

    private fun askCopy(uri: Uri, old: Program?, path: String?) {
        if (path == null) {
            // Some vendor file pickers only grant the EXE. Keep its siblings
            // available by letting the user choose the game tree directly.
            dialog().setTitle(t("Chọn thư mục game", "Choose game folder"))
                .setMessage(t("Trình chọn tệp chỉ cho phép đọc EXE. Chọn thư mục chứa game để dùng cả dữ liệu đi kèm.",
                    "The picker only provided the EXE. Choose its game folder to include the other files."))
                .setNegativeButton(cancel, null)
                .setNeutralButton(t("Chép EXE", "Copy EXE")) { _, _ -> copy(uri, old, null, false) }
                .setPositiveButton(t("Chọn thư mục", "Choose folder")) { _, _ ->
                    changing = old
                    pick(TREE)
                }.show()
            return
        }
        dialog().setTitle(t("Chép vào ứng dụng?", "Copy into the app?"))
            .setMessage(t("Không đọc trực tiếp được. Chép toàn bộ thư mục có thể tốn nhiều dung lượng.",
                "Direct access unavailable. Copying the entire folder may use significant storage."))
            .setNegativeButton(cancel, null)
            .setPositiveButton(t("Chép", "Copy")) { _, _ -> copy(uri, old, path, false) }.show()
    }

    private fun copy(uri: Uri, old: Program?, path: String?, small: Boolean) {
        work(t("Đang chép…", "Copying…"), { task ->
            val dir = java.nio.file.Files.createTempDirectory(Store.imports(a).toPath(), "game-").toFile()
            try {
                if (path != null) {
                    val count = Files.copyTree(a, uri, dir, task::check, if (small) Files.AUTO_COPY else Long.MAX_VALUE) { status ->
                        a.runOnUiThread { if (job === task) progress?.setMessage(status) }
                    }
                    task.check()
                    require((!small || count == 1) && File(dir, path).isFile)
                    dir
                } else {
                    val resolver = a.contentResolver
                    val name = resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null,null,null)?.use {
                        if (it.moveToFirst()) it.getString(0) else null
                    } ?: "game.exe"
                    require(name.endsWith(".exe", true) && '/' !in name && '\\' !in name)
                    val target = File(dir, name)
                    requireNotNull(resolver.openInputStream(uri)).use { input ->
                        target.outputStream().use { output ->
                            val buf = ByteArray(65536)
                            while (true) {
                                task.check()
                                val n = input.read(buf)
                                if (n < 0) break
                                output.write(buf, 0, n)
                            }
                        }
                    }
                    target
                }
            } catch (e: Exception) { dir.deleteRecursively(); throw e }
        }) { result ->
            if (path == null) select(result, old) else addSelected(result, File(result, path), old)
        }
    }

    fun select(file: File, old: Program? = null) {
        if (!file.isDirectory) { addSelected(file, file, old); return }
        work(t("Đang tìm EXE…", "Finding EXEs…"), { Library.scan(file, it, manual = true) }) { list ->
            choosePath(list.map { it.relativeTo(file).path }) { addSelected(file, File(file, it), old) }
        }
    }

    private fun addSelected(file: File, exe: File, old: Program?) {
        if (!exe.extension.equals("exe", true)) { tell(t("Hãy chọn EXE", "Select an EXE")); return }
        val dir = when {
            file.isDirectory -> file
            old != null && exe.path.startsWith(old.folder.path + "/") -> old.folder
            else -> exe.parentFile!!
        }
        val title = Programs.tidy(exe.nameWithoutExtension)
        val item = Program(old?.name ?: title, exe, old?.args.orEmpty(), library = true, folder = dir, query = Covers.clean(title))
        if (file.isDirectory) commit(old, item) else edit(item, old)
    }

    fun manage(p: Program) {
        val options = arrayOf(t("Tên và tham số", "Name and arguments"), t("Đổi EXE", "Change EXE"),
            t("Dung lượng thư mục", "Folder size"), t("Gỡ khỏi kho", "Remove from library"))
        dialog().setTitle(p.name).setItems(options) { _, i ->
            when (i) {
                0 -> edit(p, p)
                1 -> dialog().setTitle(t("Đổi EXE", "Change EXE")).setItems(arrayOf(
                    t("Trong thư mục game", "Inside game folder"), t("Chọn từ máy hoặc OTG", "Choose from phone or OTG")
                )) { _, which -> if (which == 0) select(p.folder, p) else add(p) }.show()
                2 -> work(p.folder.path, { Library.size(p.folder, it) }) {
                    tell(Formatter.formatFileSize(a, it) + "\n" + p.folder.path)
                }
                else -> dialog().setTitle(p.name).setMessage(t("Chỉ gỡ khỏi kho. Giữ nguyên tệp game.", "Remove the entry and keep all game files?"))
                    .setNegativeButton(cancel, null).setPositiveButton(t("Gỡ", "Remove")) { _, _ -> commit(p, null) }.show()
            }
        }.show()
    }

    private fun edit(p: Program, old: Program?) {
        val fields = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }
        fun field(label: String, value: String, max: Int) = EditText(a).apply {
            fields.addView(TextView(a).also { it.text = label })
            setSingleLine(max == 120)
            maxLines = 4
            filters = arrayOf(InputFilter.LengthFilter(max))
            setText(value)
            fields.addView(this)
        }
        val name = field(t("Tên game", "Game name"), p.name, 120)
        val args = field(t("Tham số · mỗi dòng một tham số", "Arguments · one per line"), p.args.joinToString("\n"), 4096)
        if (Store.prefs(a).getBoolean("covers.online", false) && p.query.isNotEmpty())
            fields.addView(TextView(a).apply { text = t("Tìm bìa trên Steam · ", "Steam cover search · ") + p.query })
        dialog().setTitle(p.exe.name).setView(fields)
            .setNegativeButton(cancel, null).setPositiveButton(t("Lưu", "Save")) { _, _ ->
                val title = name.text.toString().trim()
                val values = args.text.lines().filter { it.isNotEmpty() }
                if (title.isBlank() || values.size > 128) tell(t("Cần tên và tối đa 128 tham số", "Enter a name and up to 128 arguments"))
                else commit(old, Program(title, p.exe, values, p.cover, true, p.folder, p.query))
            }.show()
    }

    private fun commit(old: Program?, p: Program?) {
        work(t("Đang lưu…", "Saving…"), { task ->
            task.check()
            Library.change(a, old, p)
        }) {
            refresh()
            if (p != null) {
                tell(t("Đã lưu vào kho · ", "Saved to library · ") + p.name)
                loadCover(p)
            }
        }
    }
}
