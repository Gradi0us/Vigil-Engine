package com.vigil.engine

import android.Manifest
import android.app.Activity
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
    private companion object { const val PICK = 1; const val COPY = 2; val SIZES = Store.SIZES + listOf("1024x768", "800x600") }
    private lateinit var page: LinearLayout
    private var vietnamese = false
    private var tab = 0
    @Volatile private var busy = false
    @Volatile private var stop = false
    private var output: TextView? = null
    private var lastText = ""

    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()
    private fun toast(s: String) = Toast.makeText(this, s, Toast.LENGTH_LONG).show()
    private fun label(s: String, size: Float = 14f) = TextView(this).apply { text = s; textSize = size; setPadding(0, dp(4), 0, dp(4)) }
    private fun button(s: String, act: () -> Unit) = Button(this).apply { text = s; isAllCaps = false; setSingleLine(false); minWidth = 0; setPadding(dp(4), dp(6), dp(4), dp(6)); setOnClickListener { act() } }
    private fun row(vararg v: View) = LinearLayout(this).apply { v.forEach { addView(it, LinearLayout.LayoutParams(0, -2, 1f)) } }

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        Look.initLanguage(this)
        if (packageName == "com.vigil.pc") {
            startActivity(Intent(this, DesktopActivity::class.java))
            finish()
            return
        }
        vietnamese = Look.vi()
        val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; fitsSystemWindows = true; setPadding(dp(12), dp(4), dp(12), dp(4)) }
        box.addView(row(*listOf(Look.t("Chương trình", "Programs"), Look.t("Tự kiểm", "Tests"), Look.t("Tối ưu", "Tune"), Look.t("Kết quả", "Results")).mapIndexed { i, s -> button(s) { tab = i; show() } }.toTypedArray()))
        page = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        box.addView(page, LinearLayout.LayoutParams(-1, 0, 1f))
        setContentView(box)
        tab = state?.getInt("tab") ?: 0
        // Private one-shot QA request. No external intent, command line or persistent profile edits.
        val request = File(filesDir, "qa189.request")
        if (state == null && applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0 &&
            request.isFile && request.length() in 1L..4096L) {
            val lines = runCatching { request.readLines() }.getOrNull()
            if (request.delete() && lines != null && lines.size in 2..5 && (lines.size < 5 || lines[4] in setOf("internal","external")) && (lines.size < 4 || lines[3] in setOf("0", "2")) &&
                (lines.size == 2 || lines[2] in setOf("off", "on", "dispatch", "apis", "apis-fresh", "cpu-cold", "cpu-strict")) && lines[0] in setOf("configured","full","desktop")) {
                val exe = File(lines[1])
                if (exe.isAbsolute && exe.extension.equals("exe", true) && exe.isFile && exe.canRead()) {
                    // The shared desktop runs its own normal EnvironmentUi check.
                    // Do not silently apply fullscreen-only overrides in this mode.
                    if (lines[0] == "desktop") {
                        if (lines.size == 3 && lines[2] in setOf("off", "apis")) {
                            startActivity(Launch.qaDesktop(this, exe, lines[2] == "apis"))
                            return
                        }
                        show()
                        return
                    }
                    EnvironmentUi(this).open(Program(exe.name, exe, emptyList())) {
                        val mask = if (lines[0] == "full") 31 else it.driverMask
                        val audit = lines.getOrNull(2) in setOf("apis", "apis-fresh")
                        startActivity(Launch.intent(this, it.exe, it.args, mask,
                            history = !audit && lines.getOrNull(2) != "off", dispatchOnly = lines.getOrNull(2) == "dispatch",
                            qaTemp = lines.getOrNull(4), qaApis = audit,
                            qaCpu = lines.getOrNull(2)?.takeIf { rule -> rule.startsWith("cpu-") }).apply {
                            if (lines.getOrNull(2) == "apis-fresh") putExtra("qaFreshPrefix", true)
                            lines.getOrNull(3)?.toIntOrNull()?.let { mode -> putExtra("metric", mode) }
                        })
                    }
                    return
                }
            }
        }
        if (state == null && StorageProbe186.pending(this)) {
            tab = 3
            show()
            background { say(StorageProbe186.run(applicationContext)) }
            return
        }
        if (state == null && intent.getBooleanExtra("npu_test", false) &&
            (applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0) {
            intent.removeExtra("npu_test")
            startActivity(Intent(this, NpuActivity::class.java))
            return
        }
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 9)
    }
    override fun onSaveInstanceState(o: Bundle) { super.onSaveInstanceState(o); o.putInt("tab", tab) }
    override fun onResume() {
        super.onResume()
        if (isFinishing || busy) return
        Look.initLanguage(this)
        if (vietnamese != Look.vi()) recreate() else show()
    }
    private fun show() {
        page.removeAllViews(); output = null
        when (tab) { 0 -> programs(); 1 -> check(); 2 -> tune(); else -> results() }
    }

    /** Một việc dài mỗi lúc. Máy không được ngủ giữa chừng, vì màn hình tắt là app bị bóp xung. */
    private fun background(work: () -> Unit) {
        if (busy) { toast(Look.t("Đang bận việc khác, chờ xong hoặc bấm Dừng", "Wait for the current task to finish or tap Stop.")); return }
        busy = true; stop = false
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        thread(name = "vigil-viec") {
            try { work() } catch (e: Exception) { say(e.userText()) } finally { busy = false; runOnUiThread { window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON) } }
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
        page.addView(row(button(Look.t("Máy Windows", "Desktop")) { startActivity(Launch.desktop(this, null)) }, button(Look.t("Thêm thư mục game", "Add folder")) { addFolder() }, button(Look.t("Chép game vào app", "Copy game")) { startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), COPY) }))
        val size = Spinner(this).apply {
            val all = SIZES
            adapter = ArrayAdapter(context, android.R.layout.simple_spinner_dropdown_item, all); setSelection(all.indexOf(Store.base(context)).coerceAtLeast(0))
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
        val extra = EditText(this).apply { setSingleLine(); hint = Look.t("Lựa chọn thêm, ví dụ: --tso VIGIL_SND_LIMIT=1", "Extra options, e.g. --tso VIGIL_SND_LIMIT=1"); setText(Store.extra(context)); setOnFocusChangeListener { _, has -> if (!has) p.edit().putString("extra", text.toString()).apply() } }
        page.addView(extra)
        val note = label(Look.t("Đang tìm...", "Searching…"))
        val list = ListView(this)
        page.addView(note); page.addView(list, LinearLayout.LayoutParams(-1, 0, 1f))
        thread(name = "vigil-tim") {
            val from = (listOf(Store.games(this), Store.outside(this)) + Store.folders(this) + try { SelfTest.unpack(this) } catch (_: IOException) { Store.samples(this) })
            try { Core.requireLoaded() } catch (e: IOException) {
                runOnUiThread { note.text = e.userText() }
                return@thread
            }
            val found = from.flatMap { d ->
                try { Library.scan(d, Core.Job(), manual = false).map { Pair(d, it) } } catch (_: IOException) { emptyList() }
            }.take(1000)
            runOnUiThread {
                if (tab != 0) return@runOnUiThread
                note.text = if (found.none { it.first != Store.samples(this) }) Look.t("Chưa có game. Bấm một trong hai nút trên, hoặc chép vào:\n${Store.outside(this).path}\nBên dưới là các mẫu thử có sẵn.", "No games yet. Add a folder or copy games to:\n${Store.outside(this).path}\nTry the samples below.") else Look.t("Chạm: mở. Giữ: thêm lựa chọn.", "Tap to open. Hold for options.")
                list.adapter = ArrayAdapter(this, android.R.layout.simple_list_item_1, found.map { (d, f) -> f.path.removePrefix(d.path + "/") + "\n" + (if (d == Store.samples(this)) Look.t("mẫu thử", "sample") else d.name) })
                list.setOnItemClickListener { _, _, i, _ -> p.edit().putString("extra", extra.text.toString()).apply(); play(found[i].second, emptyList()) }
                list.setOnItemLongClickListener { _, _, i, _ -> p.edit().putString("extra", extra.text.toString()).apply(); more(found[i].first, found[i].second); true }
            }
        }
    }
    private fun play(exe: File, args: List<String>) {
        if (busy) { toast(Look.t("Đang chạy phép thử, chờ xong đã", "Wait for the test to finish.")); return }
        if (!exe.canRead()) { toast(Look.t("Không đọc được ${exe.path}. Cấp lại quyền truy cập mọi tệp", "Can't read ${exe.path}. Allow access to all files again.")); return }
        EnvironmentUi(this).open(Program(exe.name, exe, args)) { startActivity(Launch.intent(this, it.exe, it.args, it.driverMask)) }
    }
    private fun more(dir: File, exe: File) {
        val rows = mutableListOf(Look.t("Mở kèm tham số", "Run with arguments"), Look.t("Chạy như cửa sổ lệnh, xem chữ in ra", "Run in a console and show output"), Look.t("Kiểm hàm Windows còn thiếu", "Check for missing Windows functions"))
        if (dir in Store.folders(this)) rows.add(Look.t("Bỏ thư mục ${dir.name} khỏi danh sách", "Remove ${dir.name} from the list"))
        GlassDialog(this).setTitle(exe.name).setItems(rows.toTypedArray()) { _, i ->
            when (i) {
                0 -> { val t = EditText(this); GlassDialog(this).setTitle(Look.t("Tham số", "Arguments")).setView(t).setPositiveButton(Look.t("Mở", "Run")) { _, _ -> play(exe, t.text.toString().split(' ').filter { it.isNotEmpty() }) }.show() }
                1 -> { tab = 3; show(); background { say(Look.t("Đang chạy ${exe.name}...", "Running ${exe.name}…")); val r = Runner.exe(this, exe, emptyList(), emptyMap(), 120); say("${r.out}\n${EngineText.messages(r.err)}\n[${if (r.cut) Look.t("quá 120 giây, đã cắt", "timed out after 120 seconds") else Look.t("mã thoát ${r.code}", "exit code ${r.code}")}, ${r.ms} ms]") } }
                2 -> { tab = 3; show(); background { say(Look.t("Đang xem ${exe.name}...", "Checking ${exe.name}…")); val r = Runner.program(Store.runner(this), listOf("--root", Store.root(this).path, "--check", exe.path), Store.env(this), exe.parentFile ?: filesDir, 60); say(r.out + EngineText.messages(r.err)) } }
                else -> { Store.dropFolder(this, dir); show() }
            }
        }.show()
    }

    // ---- quyền và thư mục ----
    private fun mayReadAll() = if (Build.VERSION.SDK_INT >= 30) Environment.isExternalStorageManager() else checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
    private fun addFolder() {
        if (mayReadAll()) { startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK); return }
        GlassDialog(this).setTitle(Look.t("Cần quyền truy cập mọi tệp", "All files access needed"))
            .setMessage(Look.t("Chương trình Windows mở tệp bằng đường dẫn thật, nên Vigil Engine cần quyền này để chạy game ngay tại chỗ bạn để nó. App chỉ đọc và ghi trong thư mục bạn chọn và chỗ game tự ghi.\n\nKhông muốn cấp thì dùng nút \"Chép game vào app\": không cần quyền gì, chạy còn nhanh hơn, nhưng tốn thêm chỗ.", "Windows programs use file paths. Vigil Engine needs this permission to run games where you keep them. It only accesses the folder you choose and files the game writes.\n\nTo skip this permission, tap “Copy game”. This runs faster but uses more storage."))
            .setPositiveButton(Look.t("Mở phần cài đặt", "Open settings")) { _, _ ->
                if (Build.VERSION.SDK_INT < 30) requestPermissions(arrayOf(Manifest.permission.WRITE_EXTERNAL_STORAGE), 8)
                else try { startActivity(Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:$packageName"))) } catch (_: android.content.ActivityNotFoundException) { startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)) }
            }.setNegativeButton(Look.t("Thôi", "Cancel"), null).show()
    }
    @Deprecated("Requires AndroidX")
    override fun onActivityResult(ask: Int, result: Int, data: Intent?) {
        super.onActivityResult(ask, result, data)
        val tree = data?.data ?: return
        if (result != RESULT_OK) return
        if (ask == PICK) {
            val f = Files.pathOf(tree)
            if (f == null || !f.isDirectory || !f.canRead()) toast(Look.t("Không mở được thư mục này bằng đường dẫn thật. Dùng nút Chép game vào app", "Can't access this folder by path. Tap “Copy game” instead.")) else { Store.addFolder(this, f); show() }
        } else if (ask == COPY) {
            val name = (Files.pathOf(tree)?.name ?: "game-${Store.stamp()}").ifEmpty { "game" }
            tab = 3; show()
            background { val n = Files.copyTree(this, tree, File(Store.games(this), name)) { say(it) }; say(Look.t("Đã chép $n tệp vào app: $name\nMở trang Chương trình để chạy.", "Copied $n files into the app: $name\nGo to Programs to play.")) }
        }
    }

    // ---- tự kiểm ----
    private fun check() {
        page.addView(label(Look.t("Chạy các chương trình thử của engine trong tiến trình riêng, rồi ghi một tệp để gửi lại. Mất vài phút, cứ để máy mở.", "Run engine tests in a separate process and save a report to share. Keep the screen on for a few minutes.")))
        page.addView(row(button(Look.t("Bắt đầu", "Start")) { background { val f = SelfTest.run(this, { stop }) { say(it) }; Store.prefs(this).edit().putString("last-check", f.path).apply() } }, button(Look.t("Dừng", "Stop")) { stop = true }, button(Look.t("Gửi kết quả", "Share")) { send("last-check") }))
        page.addView(console(), LinearLayout.LayoutParams(-1, 0, 1f))
    }
    private fun send(key: String) {
        val f = Store.prefs(this).getString(key, null)?.let { File(it) }
        if (f == null || !f.isFile) toast(Look.t("Chưa có kết quả. Bấm nút đo trước", "No results yet. Run a test first.")) else Files.export(this, f)?.let { toast(it) }
    }

    // ---- tối ưu ----
    private fun tune() {
        page.addView(row(button(Look.t("Đo nhanh", "Quick test")) { measure(false) }, button(Look.t("Đo từng công tắc", "Test each")) { measure(true) }, button(Look.t("Dừng", "Stop")) { stop = true }, button(Look.t("Gửi bảng", "Share")) { send("last-tune") }))
        page.addView(label(Look.t("Các công tắc dưới đây áp cho lần mở chương trình sau. Chọn mức nén ảnh trong Cài đặt → Hình ảnh.", "Changes apply next time you start a program. Set texture compression in Settings → Graphics."), 12f))
        val rows = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        HardwareSettings.show(this, rows)
        val p = Store.prefs(this)
        rows.addView(Switch(this).apply { text = Look.t("Gợi ý hiệu năng cho Android (ADPF)\ncần Android 13 trở lên", "Android performance hints (ADPF)\nRequires Android 13 or later"); isChecked = p.getBoolean("hint", true); setOnCheckedChangeListener { _, on -> p.edit().putBoolean("hint", on).apply() } })
        val list = try { Engine.optList() } catch (e: UnsatisfiedLinkError) { rows.addView(label(Look.t("Không nạp được engine", "Can't load the engine"))); emptyList() }
        rows.addView(Switch(this).apply {
            text = Look.t("Hiệu năng cao\nBật cùng lúc: %s. Không đổi hình. Nóng máy và tốn pin hơn", "High performance\nEnables %s. Same graphics, more heat and battery use.").format(list.filter { it.fast }.joinToString(", ") { it.name }); textSize = 16f; setPadding(0, dp(10), 0, dp(10))
            isChecked = Store.fast(context); setOnCheckedChangeListener { _, on -> Store.setFast(context, on); for (o in list) if (o.fast) Store.setOpt(context, o.name, null); show() }
        })
        for (o in list.filterNot { it.name == "gpu.astc" || it.name == "cpu.cache" }) rows.addView(Switch(this).apply {
            text = "${o.name}${if (o.def) "" else Look.t(" (mặc định tắt)", " (off by default)")}\n${o.what}"; setPadding(0, dp(6), 0, dp(6))
            isChecked = Store.optChoice(context, o.name) ?: (o.def || o.fast && Store.fast(context))
            setOnCheckedChangeListener { _, on -> Store.setOpt(context, o.name, if (on == (o.def || o.fast && Store.fast(context))) null else on) }
        })
        rows.addView(button(Look.t("Trả hết về mặc định", "Reset all to defaults")) { HardwareSettings.reset(this); Store.setFast(this, false); for (o in list) Store.setOpt(this, o.name, null); show() })
        page.addView(ScrollView(this).apply { addView(rows) }, LinearLayout.LayoutParams(-1, 0, 1f))
        page.addView(console(), LinearLayout.LayoutParams(-1, 0, 1f))
    }
    private fun measure(each: Boolean) = background { val f = Tune.run(this, each, 3, { stop }) { say(it) }; Store.prefs(this).edit().putString("last-tune", f.path).apply() }

    // ---- kết quả và nhật ký ----
    private fun results() {
        val files = Store.results(this).listFiles()?.filter { it.isFile }?.sortedByDescending { it.lastModified() } ?: emptyList()
        val s = Spinner(this).apply { adapter = ArrayAdapter(context, android.R.layout.simple_spinner_dropdown_item, listOf(Look.t("(đang chạy)", "(running)")) + files.map { it.name }) }
        s.onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
            override fun onItemSelected(a: AdapterView<*>?, v: View?, i: Int, id: Long) { if (i > 0) read(files[i - 1]) }
            override fun onNothingSelected(a: AdapterView<*>?) {}
        }
        page.addView(row(s, button(Look.t("Gửi tệp này", "Share file")) { files.getOrNull(s.selectedItemPosition - 1)?.let { f -> Files.export(this, f)?.let { toast(it) } } }))
        page.addView(console(), LinearLayout.LayoutParams(-1, 0, 1f))
        if (!busy) files.firstOrNull { it.name.startsWith("fps-") }?.let { f -> thread { val t = try { FpsLog.summary(f) } catch (_: IOException) { "" }; val exits = SelfTest.exits(this); runOnUiThread { if (tab == 3 && !busy) say(Look.t("Lần chơi gần nhất:\n$t\n\n$exits\nChọn một tệp ở trên để xem.", "Last session:\n$t\n\n$exits\nSelect a file above to view it.")) } } }
    }
    private fun read(f: File) = thread {
        val t = try { f.inputStream().use { i -> val from = maxOf(0L, f.length() - 200_000); i.skip(from); i.readBytes().toString(Charsets.UTF_8) } } catch (e: IOException) { e.userText() }
        val display = when (f.extension) {
            "txt", "log" -> EngineText.messages(t)
            "csv" -> EngineText.csv(t)
            else -> t
        }
        runOnUiThread { output?.text = display }
    }.let { }
}

class NpuActivity : Activity() {
    private external fun measure(path: String): Boolean

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        val report = File(Store.results(this), "npu.txt")
        setContentView(TextView(this).apply { text = "NPU…\n${report.path}" })
        if (state != null) { finish(); return }
        // Chỉ tiến trình :npu bị dừng khi driver kẹt trong lời gọi đồng bộ.
        thread(isDaemon = true, name = "npu-watch") {
            var size = -1L
            var idle = 0
            while (idle < 60) {
                Thread.sleep(1000)
                val current = report.length()
                idle = if (current == size) idle + 1 else 0
                size = current
            }
            try { report.appendText("\nwatchdog timeout 60s\n") }
            finally { android.os.Process.killProcess(android.os.Process.myPid()) }
        }
        thread(name = "npu-test") {
            try {
                report.writeText("loading vigilnpu\n")
                System.loadLibrary("vigilnpu")
                check(measure(report.absolutePath))
            } catch (e: Throwable) {
                report.appendText("${e.userText()}\n")
            } finally {
                runOnUiThread {
                    finish()
                    android.os.Process.killProcess(android.os.Process.myPid())
                }
            }
        }
    }
}
