package com.vigil.engine.ui.apps

import com.vigil.engine.*
import com.vigil.engine.ui.shell.*
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.*
import java.io.File
import android.os.Environment
import android.text.TextUtils
import android.text.format.Formatter
import java.nio.file.Files as Nio
import java.nio.file.Path
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import kotlin.concurrent.thread
import android.widget.LinearLayout.LayoutParams as Line

internal object DesktopFiles {
    fun valid(n: String) = n.isNotBlank() && n != "." && n != ".." && n.none { it in "\\/:*?\"<>|" || it.code < 32 }
    fun free(dir: File, name: String): File {
        val dot = name.lastIndexOf('.').takeIf { it > 0 } ?: name.length
        var result = File(dir, name)
        var i = 2
        while (Nio.exists(result.toPath(), NOFOLLOW_LINKS)) {
            result = File(dir, name.substring(0, dot) + " (${i++})" + name.substring(dot))
        }
        return result
    }
    fun remove(path: Path) {
        if (Nio.isDirectory(path, NOFOLLOW_LINKS)) Nio.newDirectoryStream(path).use { it.forEach(::remove) }
        Nio.delete(path)
    }
    private fun copy(from: Path, to: Path) {
        require(!Nio.isSymbolicLink(from))
        if (Nio.isDirectory(from, NOFOLLOW_LINKS)) {
            Nio.createDirectory(to)
            Nio.newDirectoryStream(from).use { files -> files.forEach { copy(it, to.resolve(it.fileName)) } }
        } else {
            require(Nio.isRegularFile(from, NOFOLLOW_LINKS))
            Nio.copy(from, to)
        }
    }
    fun transfer(source: File, dir: File, move: Boolean) {
        val src = source.toPath()
        require(!dir.canonicalFile.toPath().startsWith(source.canonicalFile.toPath()))
        require(!Nio.isSymbolicLink(src))
        if (move && source.parentFile?.canonicalFile == dir.canonicalFile) return
        val dest = free(dir, source.name).toPath()
        if (move && runCatching { Nio.move(src, dest) }.isSuccess) return
        copy(src, dest)
        if (move) remove(src)
    }
}

internal class FilesApp(a: DesktopActivity) : DesktopApp(a, "files", AppIcon.Kind.FILES, 720, 260) {
    override val name get() = t("Quản lý tệp", "File Manager")
    val trash = File(a.filesDir, "desktop-trash")
    private val bin get() = t("Thùng rác", "Trash")
    private val newFolder get() = t("Thư mục mới", "New folder")
    private val paste get() = t("Dán vào đây", "Paste here")
    private val cancel get() = t("Hủy", "Cancel")
    private val rename get() = t("Đổi tên", "Rename")
    private val history = mutableListOf(Store.root(a))
    private var cursor = 0
    private val here get() = history[cursor]
    override val detail get() = here.path
    private var held: Pair<File, Boolean>? = null
    private var mode = 0
    private var query = ""
    private var places = emptyList<Pair<String, File>>()
    private var files: AbsListView? = null
    private var displayed: File? = null
    override val list get() = files
    private var generation = 0
    private data class Entry(val file: File, val dir: Boolean, val size: String) {
        val exe = !dir && (file.extension.equals("exe", true) || file.extension.equals("jar", true))
    }
    override fun build() {
        side.plain = true
        val find = SearchField(a, t("Tìm tệp", "Find files"))
        find.input.setText(query)
        find.onQuery = { query = it; refresh() }
        tools.actions.addView(find, dp(154), dp(Dim.HIT))
        tools.addRight(action(Icon.CHEVRON_UP, t("Lên một cấp", "Up one level")) { up() })
        tools.addRight(action(Icon.PLUS, newFolder, ::create))
        tools.addRight(action(Icon.COLUMNS, t("Kiểu xem", "View mode")) { apps.popup(tools.actions, modes()) })
        storageChanged()
    }
    fun storageChanged() {
        if (!alive) return
        places = listOf(t("Ổ C", "Drive C") to Store.root(a), t("Game", "Games") to Store.games(a),
            t("Đã chép", "Imported") to Store.imports(a), t("Sao lưu", "Backups") to File(a.filesDir, "backups"),
            t("Từ máy tính", "From computer") to Store.outside(a),
            t("Điện thoại", "Phone") to Environment.getExternalStorageDirectory(),
            t("Tải xuống", "Downloads") to Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS)
        ) + Otg.places(a) + Store.folders(a).map { it.name to it } + (bin to trash)
        side.items = places.map { (title, dir) ->
            Sidebar.Item(dir.path, when (dir) {
                trash -> Icon.TRASH
                Store.root(a) -> Icon.DISK
                else -> if (dir.path.startsWith("/storage/") && !dir.path.startsWith("/storage/emulated/")) Icon.USB else Icon.FOLDER
            }, palette.accent, title)
        }
        side.onSelect = { navigate(File(it)) }
        refresh()
    }
    fun navigate(folder: File) {
        if (folder != here) {
            history.subList(cursor+1, history.size).clear()
            history.add(folder)
            cursor++
        }
        refresh()
    }
    private fun up(): Boolean {
        if (places.any { it.second == here }) return false
        navigate(here.parentFile ?: return false)
        return true
    }
    override fun back(): Boolean {
        if (cursor == 0) return up()
        cursor--
        refresh()
        return true
    }
    private fun modes() = listOf(Icon.LIST to t("Danh sách", "List"), Icon.GRID to t("Biểu tượng", "Icons"),
        Icon.COLUMNS to t("Cột", "Columns")).mapIndexed { i, pair ->
            MenuItem(pair.second, pair.first, mode == i) { mode = i; refresh() }
        }
    override fun menus() = listOf(
        MenuGroup(t("Tệp", "File"), listOf(MenuItem(newFolder, Icon.PLUS, action = ::create)) +
            places.map { (n, f) -> MenuItem(n, Icon.FOLDER) { navigate(f) } }),
        MenuGroup(t("Sửa", "Edit"), if (held == null) emptyList() else listOf(MenuItem(paste, action = ::pasteHere))),
        MenuGroup(t("Xem", "View"), modes())
    )
    private fun work(action: () -> Unit) {
        if (GameDeparture.fileWrites > 0) {
            a.toast(t("Đang xử lý tệp", "File operation in progress"))
            return
        }
        GameDeparture.fileWrites++
        thread(name = "vigil-files") {
            val error = runCatching(action).exceptionOrNull()
            a.runOnUiThread {
                GameDeparture.fileWrites--
                if (!a.isDestroyed && shelf.worker.active) {
                    if (error != null) a.toast(t("Không thể hoàn tất", "Could not finish") + " · " + error.userText())
                    apps.dock.refresh()
                    refresh()
                    shelf.reload()
                }
            }
        }
    }
    private fun ask(title: String, initial: String, commit: (String) -> Unit) {
        val input = EditText(a).apply {
            Ui.style(this, Type.BODY, 400, palette.text)
            contentDescription = title
            setSingleLine()
            imeOptions = android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI
            setText(initial)
            setSelection(initial.length)
        }
        GlassDialog(a).setTitle(title).setView(input)
            .setPositiveButton(t("Xong", "Done")) { _, _ ->
                val n = input.text.toString().trim()
                if (DesktopFiles.valid(n)) commit(n) else a.toast(t("Tên không hợp lệ", "Invalid name"))
            }.setNegativeButton(cancel, null).show()
    }
    private fun create() {
        val dir = here
        ask(newFolder, "") { n -> work { Nio.createDirectory(File(dir, n).toPath()) } }
    }
    private fun pasteHere() {
        val (src, move) = held ?: return
        val dir = here
        a.toast(t("Đang chép ${src.name}", "Copying ${src.name}"))
        if (GameDeparture.fileWrites == 0) held = null
        work { DesktopFiles.transfer(src, dir, move) }
    }
    private fun confirm(title: String, action: () -> Unit) {
        GlassDialog(a).setTitle(title).setMessage(t("Không thể hoàn tác.", "This cannot be undone."))
            .setPositiveButton(t("Xóa", "Delete")) { _, _ -> work(action) }.setNegativeButton(cancel, null).show()
    }
    fun trashMenu() = listOf(MenuItem(bin, Icon.TRASH) { navigate(trash); apps.open(id) },
        MenuItem(t("Dọn thùng rác", "Empty trash")) {
            confirm(t("Xóa hết trong thùng rác?", "Empty trash?")) {
                require(!Nio.isSymbolicLink(trash.toPath()))
                if (trash.exists()) Nio.newDirectoryStream(trash.toPath()).use { it.forEach(DesktopFiles::remove) }
            }
        })
    private fun menu(row: Entry) = buildList<MenuItem> {
        val f = row.file
        if (row.dir || f.extension.equals("exe", true)) add(MenuItem(t("Thêm vào kho", "Add to library")) { shelf.library.select(f) })
        if (row.exe) {
            val p = Program(Programs.tidy(f.nameWithoutExtension), f)
            add(MenuItem(t("Mở trong cửa sổ", "Open in a window")) { a.run(p, false) })
            add(MenuItem(t("Mở toàn màn hình", "Open full screen")) { a.run(p, true) })
            add(MenuItem(t("Cấu hình game", "Game settings")) { apps.settings(p) })
        }
        add(MenuItem(t("Chép", "Copy")) { held = f to false; refresh() })
        add(MenuItem(t("Cắt", "Cut")) { held = f to true; refresh() })
        add(MenuItem(rename) { ask(rename, f.name) { n -> work { Nio.move(f.toPath(), f.toPath().resolveSibling(n)) } } })
        if (!f.toPath().startsWith(trash.toPath())) add(MenuItem(t("Đưa vào thùng rác", "Move to trash"), Icon.TRASH) {
            work { trash.mkdirs(); DesktopFiles.transfer(f, trash, true) }
        })
        add(MenuItem(t("Xóa vĩnh viễn", "Delete permanently")) {
            confirm(t("Xóa ${f.name}?", "Delete ${f.name}?")) { DesktopFiles.remove(f.toPath()) }
        })
    }
    private inner class Rows(val rows: List<Entry>, val grid: Boolean) : BaseAdapter() {
        override fun getCount() = rows.size
        override fun getItem(i: Int) = rows[i].file
        override fun getItemId(i: Int) = i.toLong()
        override fun getView(i: Int, old: View?, parent: ViewGroup): View {
            val row = rows[i]
            val f = row.file
            val v = KitLine(a)
            v.interactive(f.name)
            if (grid) { v.orientation = LinearLayout.VERTICAL; v.gravity = Gravity.CENTER }
            val size = dp(if (grid) 46 else 28)
            val prog = Program(Programs.tidy(f.nameWithoutExtension), f)
            v.addView(if (row.exe) ImageView(a).also { shelf.icon(prog, it) }
                else Emblem(a, if (row.dir) Icon.FOLDER else Icon.FILE), size, size)
            v.addView(label(a).apply {
                text = f.name
                maxLines = if (grid) 2 else 1
                ellipsize = TextUtils.TruncateAt.MIDDLE
                gravity = if (grid) Gravity.CENTER else Gravity.START
                setPadding(dp(6), 0, dp(6), 0)
            }, if (grid) Line(-1, -2) else Line(0, -2, 1f))
            if (!grid && !row.dir) v.addView(label(a, Type.NOTE, 400, palette.text2).apply { text = row.size })
            if (f.path == shelf.place.selected || f == here) v.background = v.rounded(palette.select)
            v.setPadding(dp(12), dp(4), dp(12), dp(4))
            v.setOnLongClickListener { apps.popup(it, menu(row)); true }
            v.setOnClickListener {
                when {
                    row.dir -> navigate(f)
                    row.exe -> a.run(prog)
                    else -> a.toast(t("Chưa mở được loại tệp này", "Unsupported file type") + " · " + f.extension)
                }
            }
            return v
        }
    }
    override fun refresh() {
        if (!alive || !shelf.worker.active) return
        val dir = here
        val key = ++generation
        val filter = query.trim()
        val columns = mode == 2
        val canGoUp = dir.parentFile != null && places.none { it.second == dir }
        val parent = dir.parentFile?.takeIf { columns && canGoUp }
        val base = places.filter { dir.toPath().startsWith(it.second.toPath()) }.maxByOrNull { it.second.path.length }
        side.selected = base?.second?.path
        tools.title = base?.let { it.first + dir.path.removePrefix(it.second.path).replace("/", " › ") } ?: dir.path
        tools.back = if (cursor > 0 || canGoUp) ({ back() }) else null
        tools.forward = if (cursor+1 < history.size) ({ cursor++; refresh() }) else null
        fun scan(folder: File, q: String): List<Entry>? = folder.listFiles()?.asSequence()
            ?.filter { !it.name.startsWith(".") && it.name.contains(q, true) }
            ?.map { Entry(it, it.isDirectory, if (it.isDirectory) "" else Formatter.formatShortFileSize(a, it.length())) }
            ?.sortedWith(compareBy({ !it.dir }, { it.file.name.lowercase() }))?.toList()
        val job = shelf.worker.job
        shelf.worker.execute {
            if (dir == trash || dir == File(a.filesDir, "backups")) dir.mkdirs()
            val data = scan(dir, filter)
            val left = parent?.let { scan(it, "") }
            a.runOnUiThread {
                if (!alive || generation != key || shelf.worker.job !== job || !shelf.worker.active) return@runOnUiThread
                val mark = if (dir == displayed) capture() else null
                displayed = dir
                body.removeAllViews()
                val row = KitLine(a)
                if (left != null) row.addView(ListView(a).apply { adapter = Rows(left, false) }, Line(0, -1, .42f))
                val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }
                row.addView(col, Line(0, -1, .58f))
                if (held != null) col.addView(PushButton(a, paste).apply { setOnClickListener { pasteHere() } }, -1, -2)
                val view = if (mode == 1) GridView(a).apply { numColumns = GridView.AUTO_FIT; columnWidth = dp(102) }
                    else ListView(a).apply { divider = null }
                files = view
                view.adapter = Rows(data.orEmpty(), mode == 1)
                if (data.isNullOrEmpty()) col.addView(message(if (data == null)
                    t("Không đọc được thư mục. Kiểm tra quyền truy cập tệp.", "Cannot read folder. Check file access.")
                    else t("Không có tệp", "No files")), -1, -1)
                else col.addView(view, -1, -1)
                body.addView(row, -1, -1)
                restore(view, data.orEmpty().map { it.file.path }, mark)
            }
        }
    }
    override fun release() { generation++; files = null; super.release() }
}
