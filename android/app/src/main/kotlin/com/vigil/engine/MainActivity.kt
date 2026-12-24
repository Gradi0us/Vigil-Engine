package com.vigil.engine

import android.Manifest
import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Typeface
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.provider.Settings
import android.view.View
import android.view.WindowManager
import android.widget.AdapterView
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.EditText
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.ScrollView
import android.widget.Spinner
import android.widget.Switch
import android.widget.TextView
import android.widget.Toast
import java.io.File
import java.io.IOException
import kotlin.concurrent.thread

/** Trang chính: danh sách EXE, Tự kiểm, Tối ưu, Kết quả. Không dùng thư viện ngoài. */
class MainActivity : Activity() {
    private companion object { const val PICK = 1; const val COPY = 2; const val SIZES = "1280x720 960x540 1600x900 1920x1080 1024x768 800x600" }
    private lateinit var page: LinearLayout
    private var tab = 0
    @Volatile private var busy = false
    @Volatile private var stop = false
    private var output: TextView? = null
    private var lastText = ""

    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()
    private fun toast(s: String) = Toast.makeText(this, s, Toast.LENGTH_LONG).show()
    private fun label(s: String, size: Float = 14f) = TextView(this).apply { text = s; textSize = size; setPadding(0, dp(4), 0, dp(4)) }
    private fun button(s: String, act: () -> Unit) = Button(this).apply { text = s; isAllCaps = false; setOnClickListener { act() } }
    private fun row(vararg v: View) = LinearLayout(this).apply { v.forEach { addView(it, LinearLayout.LayoutParams(0, -2, 1f)) } }

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; fitsSystemWindows = true; setPadding(dp(12), dp(4), dp(12), dp(4)) }
        box.addView(row(*listOf("Chương trình", "Tự kiểm", "Tối ưu", "Kết quả").mapIndexed { i, s -> button(s) { tab = i; show() } }.toTypedArray()))
        page = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        box.addView(page, LinearLayout.LayoutParams(-1, 0, 1f))
        setContentView(box)
        tab = state?.getInt("tab") ?: 0
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 9)
    }
    override fun onSaveInstanceState(o: Bundle) { super.onSaveInstanceState(o); o.putInt("tab", tab) }
    override fun onResume() { super.onResume(); if (!busy) show() }
    private fun show() {
        page.removeAllViews(); output = null
        when (tab) { 0 -> programs(); 1 -> check(); 2 -> tune(); else -> results() }
    }

    /** Một việc dài mỗi lúc. Máy không được ngủ giữa chừng, vì màn hình tắt là app bị bóp xung. */
    private fun background(work: () -> Unit) {
        if (busy) { toast("Đang bận việc khác, chờ xong hoặc bấm Dừng"); return }
        busy = true; stop = false
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        thread(name = "vigil-viec") {
            try { work() } catch (e: Exception) { say("Lỗi: $e") } finally { busy = false; runOnUiThread { window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON) } }
        }
    }
    private fun say(s: String) { lastText = s; runOnUiThread { output?.text = s } }
    private fun console(): View {
        val t = TextView(this).apply { typeface = Typeface.MONOSPACE; textSize = 11f; setTextIsSelectable(true); text = lastText }
        output = t
        return ScrollView(this).apply { addView(HorizontalScrollView(context).apply { addView(t) }) }
    }

    // ---- danh sách chương trình ----
    private fun programs() {
        val p = Store.prefs(this)
        page.addView(row(button("Thêm thư mục game") { addFolder() }, button("Chép game vào app") { startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), COPY) }))
        val size = Spinner(this).apply {
            val all = SIZES.split(' ')
            adapter = ArrayAdapter(context, android.R.layout.simple_spinner_dropdown_item, all); setSelection(all.indexOf(Store.screen(context)).coerceAtLeast(0))
            onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
                override fun onItemSelected(a: AdapterView<*>?, v: View?, i: Int, id: Long) { p.edit().putString("screen", all[i]).apply() }
                override fun onNothingSelected(a: AdapterView<*>?) {}
            }
        }
        val pad = Spinner(this).apply {
            adapter = ArrayAdapter(context, android.R.layout.simple_spinner_dropdown_item, PadView.Mode.entries.map { it.label }); setSelection(p.getInt("pad", 0))
            onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
                override fun onItemSelected(a: AdapterView<*>?, v: View?, i: Int, id: Long) { p.edit().putInt("pad", i).apply() }
                override fun onNothingSelected(a: AdapterView<*>?) {}
            }
        }
        page.addView(row(size, pad))
        val extra = EditText(this).apply { setSingleLine(); hint = "Lựa chọn thêm, ví dụ: --tso VIGIL_SND_LIMIT=1"; setText(Store.extra(context)); setOnFocusChangeListener { _, has -> if (!has) p.edit().putString("extra", text.toString()).apply() } }
        page.addView(extra)
        val note = label("Đang tìm...")
        val list = ListView(this)
        page.addView(note); page.addView(list, LinearLayout.LayoutParams(-1, 0, 1f))
        thread(name = "vigil-tim") {
            val from = (listOf(Store.games(this), Store.outside(this)) + Store.folders(this) + try { SelfTest.unpack(this) } catch (_: IOException) { Store.samples(this) })
            val found = from.flatMap { d -> Files.findExe(d).map { Pair(d, it) } }.take(1000)
            runOnUiThread {
                if (tab != 0) return@runOnUiThread
                note.text = if (found.none { it.first != Store.samples(this) }) "Chưa có game. Bấm một trong hai nút trên, hoặc chép vào:\n${Store.outside(this).path}\nBên dưới là các mẫu thử có sẵn." else "Chạm: mở. Giữ: thêm lựa chọn."
                list.adapter = ArrayAdapter(this, android.R.layout.simple_list_item_1, found.map { (d, f) -> f.path.removePrefix(d.path + "/") + "\n" + (if (d == Store.samples(this)) "mẫu thử" else d.name) })
                list.setOnItemClickListener { _, _, i, _ -> p.edit().putString("extra", extra.text.toString()).apply(); play(found[i].second, emptyList()) }
                list.setOnItemLongClickListener { _, _, i, _ -> p.edit().putString("extra", extra.text.toString()).apply(); more(found[i].first, found[i].second); true }
            }
        }
    }
    private fun play(exe: File, args: List<String>) {
        if (busy) { toast("Đang chạy phép thử, chờ xong đã"); return }
        if (!exe.canRead()) { toast("Không đọc được ${exe.path}. Cấp lại quyền truy cập mọi tệp"); return }
        val p = Store.prefs(this)
        Store.envFile(this).writeText(Store.env(this).entries.joinToString("\n") { "${it.key}=${it.value.replace("\n", "")}" })
        startActivity(Intent(this, PlayActivity::class.java).putExtra(PlayActivity.EXE, exe.path).putExtra(PlayActivity.ARGS, args.toTypedArray()).putExtra(PlayActivity.SCREEN, Store.env(this)["VIGIL_SCREEN"])
            .putExtra(PlayActivity.PAD, p.getInt("pad", 0)).putExtra(PlayActivity.DRAG, p.getBoolean("drag", false)).putExtra(PlayActivity.FPS, true).putExtra(PlayActivity.HINT, p.getBoolean("hint", true)).putExtra(PlayActivity.FLAGS, Store.flags(this).joinToString(" ")))
    }
    private fun more(dir: File, exe: File) {
        val rows = mutableListOf("Mở kèm tham số", "Chạy như cửa sổ lệnh, xem chữ in ra", "Kiểm hàm Windows còn thiếu")
        if (dir in Store.folders(this)) rows.add("Bỏ thư mục ${dir.name} khỏi danh sách")
        AlertDialog.Builder(this).setTitle(exe.name).setItems(rows.toTypedArray()) { _, i ->
            when (i) {
                0 -> { val t = EditText(this); AlertDialog.Builder(this).setTitle("Tham số").setView(t).setPositiveButton("Mở") { _, _ -> play(exe, t.text.toString().split(' ').filter { it.isNotEmpty() }) }.show() }
                1 -> { tab = 3; show(); background { say("Đang chạy ${exe.name}..."); val r = Runner.exe(this, exe, emptyList(), emptyMap(), 120); say("${r.out}\n${r.err}\n[${if (r.cut) "quá 120 giây, đã cắt" else "mã thoát ${r.code}"}, ${r.ms} ms]") } }
                2 -> { tab = 3; show(); background { say("Đang xem ${exe.name}..."); val r = Runner.program(Store.runner(this), listOf("--root", Store.root(this).path, "--check", exe.path), Store.env(this), exe.parentFile ?: filesDir, 60); say(r.out + r.err) } }
                else -> { Store.dropFolder(this, dir); show() }
            }
        }.show()
    }

    // ---- quyền và thư mục ----
    private fun mayReadAll() = if (Build.VERSION.SDK_INT >= 30) Environment.isExternalStorageManager() else checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
    private fun addFolder() {
        if (mayReadAll()) { startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK); return }
        AlertDialog.Builder(this).setTitle("Cần quyền truy cập mọi tệp")
            .setMessage("Chương trình Windows mở tệp bằng đường dẫn thật, nên Vigil Engine cần quyền này để chạy game ngay tại chỗ bạn để nó. App chỉ đọc và ghi trong thư mục bạn chọn và chỗ game tự ghi.\n\nKhông muốn cấp thì dùng nút \"Chép game vào app\": không cần quyền gì, chạy còn nhanh hơn, nhưng tốn thêm chỗ.")
            .setPositiveButton("Mở phần cài đặt") { _, _ ->
                if (Build.VERSION.SDK_INT < 30) requestPermissions(arrayOf(Manifest.permission.WRITE_EXTERNAL_STORAGE), 8)
                else try { startActivity(Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:$packageName"))) } catch (_: android.content.ActivityNotFoundException) { startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)) }
            }.setNegativeButton("Thôi", null).show()
    }
    @Deprecated("Cách mới cần AndroidX")
    override fun onActivityResult(ask: Int, result: Int, data: Intent?) {
        super.onActivityResult(ask, result, data)
        val tree = data?.data ?: return
        if (result != RESULT_OK) return
        if (ask == PICK) {
            val f = Files.pathOf(tree)
            if (f == null || !f.isDirectory || !f.canRead()) toast("Không mở được thư mục này bằng đường dẫn thật. Dùng nút Chép game vào app") else { Store.addFolder(this, f); show() }
        } else if (ask == COPY) {
            val name = (Files.pathOf(tree)?.name ?: "game-${Store.stamp()}").ifEmpty { "game" }
            tab = 3; show()
            background { val n = Files.copyTree(this, tree, File(Store.games(this), name)) { say(it) }; say("Đã chép $n tệp vào app: $name\nMở trang Chương trình để chạy.") }
        }
    }

    // ---- tự kiểm ----
    private fun check() {
        page.addView(label("Chạy các chương trình thử của engine trong tiến trình riêng, rồi ghi một tệp để gửi lại. Mất vài phút, cứ để máy mở."))
        page.addView(row(button("Bắt đầu") { background { val f = SelfTest.run(this, { stop }) { say(it) }; Store.prefs(this).edit().putString("last-check", f.path).apply() } }, button("Dừng") { stop = true }, button("Gửi kết quả") { send("last-check") }))
        page.addView(console(), LinearLayout.LayoutParams(-1, 0, 1f))
    }
    private fun send(key: String) {
        val f = Store.prefs(this).getString(key, null)?.let { File(it) }
        if (f == null || !f.isFile) toast("Chưa có kết quả. Bấm nút đo trước") else Files.export(this, f)?.let { toast(it) }
    }

    // ---- tối ưu ----
    private fun tune() {
        page.addView(row(button("Đo nhanh") { measure(false) }, button("Đo từng công tắc") { measure(true) }, button("Dừng") { stop = true }, button("Gửi bảng") { send("last-tune") }))
        page.addView(label("Các công tắc dưới đây áp cho lần mở chương trình sau. Trừ gpu.astc, không công tắc nào đổi hình.", 12f))
        val rows = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        val p = Store.prefs(this)
        rows.addView(Switch(this).apply { text = "Gợi ý hiệu năng cho Android (ADPF)\ncần Android 13 trở lên"; isChecked = p.getBoolean("hint", true); setOnCheckedChangeListener { _, on -> p.edit().putBoolean("hint", on).apply() } })
        val list = try { Engine.optList() } catch (e: UnsatisfiedLinkError) { rows.addView(label("Không nạp được engine: ${e.message}")); emptyList() }
        rows.addView(Switch(this).apply {
            text = "HIỆU NĂNG CAO\nBật cùng lúc: ${list.filter { it.fast }.joinToString(", ") { it.name }}. Không đổi hình. Nóng máy và tốn pin hơn"; textSize = 16f; setPadding(0, dp(10), 0, dp(10))
            isChecked = Store.fast(context); setOnCheckedChangeListener { _, on -> Store.setFast(context, on); for (o in list) if (o.fast) Store.setOpt(context, o.name, null); show() }
        })
        for (o in list) rows.addView(Switch(this).apply {
            text = "${o.name}${if (o.def) "" else " (mặc định tắt)"}\n${o.what}"; setPadding(0, dp(6), 0, dp(6))
            isChecked = Store.optChoice(context, o.name) ?: (o.def || o.fast && Store.fast(context))
            setOnCheckedChangeListener { _, on -> Store.setOpt(context, o.name, if (on == (o.def || o.fast && Store.fast(context))) null else on) }
        })
        rows.addView(button("Trả hết về mặc định") { Store.setFast(this, false); for (o in list) Store.setOpt(this, o.name, null); show() })
        page.addView(ScrollView(this).apply { addView(rows) }, LinearLayout.LayoutParams(-1, 0, 1f))
        page.addView(console(), LinearLayout.LayoutParams(-1, 0, 1f))
    }
    private fun measure(each: Boolean) = background { val f = Tune.run(this, each, 3, { stop }) { say(it) }; Store.prefs(this).edit().putString("last-tune", f.path).apply() }

    // ---- kết quả và nhật ký ----
    private fun results() {
        val files = Store.results(this).listFiles()?.filter { it.isFile }?.sortedByDescending { it.lastModified() } ?: emptyList()
        val s = Spinner(this).apply { adapter = ArrayAdapter(context, android.R.layout.simple_spinner_dropdown_item, listOf("(đang chạy)") + files.map { it.name }) }
        s.onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
            override fun onItemSelected(a: AdapterView<*>?, v: View?, i: Int, id: Long) { if (i > 0) read(files[i - 1]) }
            override fun onNothingSelected(a: AdapterView<*>?) {}
        }
        page.addView(row(s, button("Gửi tệp này") { files.getOrNull(s.selectedItemPosition - 1)?.let { f -> Files.export(this, f)?.let { toast(it) } } }))
        page.addView(console(), LinearLayout.LayoutParams(-1, 0, 1f))
        if (!busy) files.firstOrNull { it.name.startsWith("fps-") }?.let { f -> thread { val t = try { FpsLog.summary(f) } catch (_: IOException) { "" }; runOnUiThread { if (tab == 3 && !busy) say("Lần chơi gần nhất:\n$t\n\n${SelfTest.exits(this)}\nChọn một tệp ở trên để xem.") } } }
    }
    private fun read(f: File) = thread {
        val t = try { f.inputStream().use { i -> val from = maxOf(0L, f.length() - 200_000); i.skip(from); i.readBytes().toString(Charsets.UTF_8) } } catch (e: IOException) { "$e" }
        runOnUiThread { output?.text = t }
    }.let { }
}
