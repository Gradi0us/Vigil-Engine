package com.vigil.engine

import android.app.Activity
import android.app.ActivityManager
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.Typeface
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.GradientDrawable
import android.os.Build
import android.os.Bundle
import android.text.TextUtils
import android.util.LruCache
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.widget.*
import com.vigil.engine.Look.t
import kotlin.math.roundToInt

// Both PC entry points run in :desk. Never rewrite run.env while :engine is
// alive. An intent without EXE resumes a live singleTask and cannot replay it.
internal fun Activity.gameRunning() = getSystemService(ActivityManager::class.java)
    .runningAppProcesses.orEmpty().any { it.processName == packageName + ":engine" }

/** Shared game-first entry point. The Engine edition keeps its own QA launcher. */
abstract class PcHomeActivity : Activity() {
    protected val pcHome get() = packageName == "com.vigil.pc"
    private lateinit var home: GameHome
    private var desktopFirst = false
    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        if (!pcHome) return
        Look.initLanguage(this)
        home = GameHome(this, state)
        desktopFirst = !home.shortcut(intent, state != null) && state == null &&
            intent.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY == 0 &&
            Store.prefs(this).getBoolean("home.desktop", false)
    }
    override fun onStart() {
        super.onStart()
        if (pcHome) home.departure.start()
    }
    override fun onNewIntent(next: Intent?) {
        super.onNewIntent(next)
        if (pcHome && next != null) home.shortcut(next, false)
    }
    override fun onResume() {
        super.onResume()
        if (!pcHome) return
        home.resume(desktopFirst)
        desktopFirst = false
    }
    override fun onPause() {
        if (pcHome) home.pause()
        super.onPause()
    }
    override fun onStop() {
        if (pcHome) home.stop()
        super.onStop()
    }
    override fun onDestroy() {
        if (pcHome) home.destroy()
        super.onDestroy()
    }
    override fun onSaveInstanceState(outState: Bundle) {
        if (pcHome) home.save(outState)
        super.onSaveInstanceState(outState)
    }
    @Deprecated("Uses platform document picker")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (pcHome && resultCode == RESULT_OK) data?.data?.let { home.library.result(requestCode, it) }
    }
    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (!pcHome || !hasFocus) return
        if (Build.VERSION.SDK_INT >= 30) window.insetsController?.apply {
            hide(WindowInsets.Type.systemBars())
            systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        } else @Suppress("DEPRECATION") run {
            window.decorView.systemUiVisibility = View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or
                View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
        }
    }
}

private class GameHome(private val a: Activity, state: Bundle?) {
    private val prefs = Store.prefs(a)
    private val vi = Look.vi()
    private val launch = HomeLaunch()
    private val pinned = PinnedGame()

    fun shortcut(intent: Intent, restored: Boolean): Boolean =
        pinned.offer(intent.action, restored, intent.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0)
    private val place = ReturnPlace(state)
    private var selected by place::selected
    val departure = GameDeparture(a, ::quiet)
    private var resumed = false
    private var revision = 0
    private var entries = emptyList<Program>()
    private var privateDrives = emptyMap<String, Int>()
    private var loading = false
    private var environment: EnvironmentUi? = null
    private val worker = UiWork()
    private val images = UiWork(capacity = 40)
    private val cache = object : LruCache<String, Bitmap>(3 shl 20) {
        override fun sizeOf(key: String, value: Bitmap) = value.byteCount
    }
    val library = LibraryUi(a, ::cover) { cache.evictAll(); refresh() }

    private fun dp(n: Int) = (n * a.resources.displayMetrics.density).roundToInt()
    private fun text(value: String, size: Float, color: Int = Look.TEXT, bold: Boolean = false) =
        TextView(a).apply {
            text = value
            textSize = size
            setTextColor(color)
            if (bold) typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL)
            maxLines = 1
            ellipsize = TextUtils.TruncateAt.END
        }

    private fun button(title: String, primary: Boolean = false, action: () -> Unit) =
        text(title, 14f, if (primary) Look.INK else Look.TEXT, true).apply {
            gravity = Gravity.CENTER
            minHeight = dp(48)
            minWidth = dp(48)
            setPadding(dp(16), dp(6), dp(16), dp(6))
            val r = dp(17).toFloat()
            background = Look.press(r, Look.round(if (primary) Look.TEAL else Look.PRESS, r))
            setOnClickListener { action() }
        }

    private val title = text(t("Kho game", "Game library"), 23f, bold = true)
    private val status = text(t("Đang mở kho…", "Opening library…"), 13f, Look.DIM)
    private val empty = text("", 16f, Look.DIM).apply {
        gravity = Gravity.CENTER
        maxLines = 5
        setLineSpacing(dp(4).toFloat(), 1f)
        setPadding(dp(16), dp(12), dp(16), dp(12))
    }
    private val play = button(t("Tiếp tục", "Resume"), true) { resumeGame() }
    private val add = button(t("+ Thêm game", "+ Add game"), true) { library.add() }
    private val grid = GridView(a).apply {
        numColumns = GridView.AUTO_FIT
        columnWidth = dp(198)
        horizontalSpacing = dp(14)
        verticalSpacing = dp(14)
        stretchMode = GridView.STRETCH_COLUMN_WIDTH
        selector = ColorDrawable(0)
        clipToPadding = false
        setPadding(0, dp(8), 0, dp(18))
        setOnItemClickListener { _, _, i, _ -> open(entries[i]) }
        setOnItemLongClickListener { _, _, i, _ -> options(entries[i]); true }
    }

    init {
        selected = selected ?: prefs.getString("home.last", null)
        library.restore(state)
        val bar = LinearLayout(a).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(ImageView(a).apply { setImageResource(R.drawable.ic_vigil_mark) },
                LinearLayout.LayoutParams(dp(56), dp(56)))
            addView(LinearLayout(a).apply {
                orientation = LinearLayout.VERTICAL
                addView(title)
                addView(status)
            }, LinearLayout.LayoutParams(0, -2, 1f))
            addView(play)
            addView(add)
            addView(Glyph(a, Glyph.Kind.GEAR, t("Công cụ", "Tools")).apply {
                setOnClickListener { tools() }
            }, LinearLayout.LayoutParams(dp(48), dp(48)).apply { marginStart = dp(8) })
        }
        val root = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL
            fitsSystemWindows = true
            background = GradientDrawable(GradientDrawable.Orientation.TL_BR,
                intArrayOf(0xff152e30.toInt(), 0xff10171c.toInt(), Look.INK))
            addView(bar, LinearLayout.LayoutParams(-1, -2).apply { setMargins(dp(16), dp(10), dp(20), dp(10)) })
            addView(FrameLayout(a).apply { addView(grid); addView(empty) },
                LinearLayout.LayoutParams(-1, 0, 1f).apply { setMargins(dp(24), 0, dp(24), 0) })
        }
        grid.emptyView = empty
        a.setContentView(root)
    }

    private val exitCheck = Runnable {
        if (resumed && !a.gameRunning()) {
            play.visibility = View.GONE
            add.visibility = View.VISIBLE
            reportExit()
        }
    }
    private fun reportExit() {
        worker.execute {
            PerformanceReports.flushIfPending(a)
            a.explainGameExit(false)
        }
    }
    fun resume(desktopFirst: Boolean) {
        val early = departure.resume()
        Look.initLanguage(a)
        if (vi != Look.vi()) { a.recreate(); return }
        resumed = true
        worker.start()
        images.start()
        if (desktopFirst) {
            if (!resumeGame()) a.startActivity(Intent(a, DesktopActivity::class.java))
            return
        }
        grid.isEnabled = true
        add.isEnabled = true
        val live = a.gameRunning()
        play.visibility = if (live) View.VISIBLE else View.GONE
        add.visibility = if (live) View.GONE else View.VISIBLE
        refresh()
        if (!live) {
            if (early) toast(t("Game đã đóng trước khi hiện hình.", "The game closed before its first frame."))
            reportExit()
        } else play.postDelayed(exitCheck, 800)
    }

    private fun remember() {
        if (grid.adapter == null || grid.childCount == 0) return
        val top = entries.getOrNull(grid.firstVisiblePosition)?.exe?.path
        ScrollMark.capture(grid, top)?.let { place.mark = it }
    }

    private fun quiet() {
        remember()
        revision++
        play.removeCallbacks(exitCheck)
        images.stop()
        worker.stop()
    }

    fun pause() {
        quiet()
        resumed = false
        launch.clear()
        pinned.take()
        environment?.closePrompt()
        environment = null
        loading = false
    }
    fun stop() {
        quiet()
        cache.evictAll()
        grid.adapter = null
        entries = emptyList()
        privateDrives = emptyMap()
        departure.stop()
    }
    fun save(out: Bundle) {
        library.save(out)
        remember()
        place.save(out)
        departure.saved()
    }
    fun destroy() {
        library.destroy()
        quiet()
        departure.destroy()
    }
    private fun cover(p: Program) {
        selected = p.exe.path
        val coverJob = images.job
        if (prefs.getBoolean("covers.online", false)) images.execute {
            runCatching {
                Covers.download(a, p, coverJob) {
                    a.runOnUiThread {
                        if (resumed && images.active && coverJob === images.job) {
                            cache.remove(p.exe.path)
                            (grid.adapter as? Cards)?.notifyDataSetChanged()
                        }
                    }
                }
            }
        }
    }

    private fun caption() {
        if (loading) return
        val count = entries.size
        status.text = when (count) {
            0 -> "Vigil PC"
            1 -> t("1 game · Giữ để chỉnh", "1 game · Hold to edit")
            else -> t("$count game · Giữ để chỉnh", "$count games · Hold to edit")
        }
    }
    private fun refresh() {
        if (!resumed || loading || !worker.active) return
        remember()
        val generation = ++revision
        worker.execute {
            val result = runCatching { Programs.find(a) }
            val privateSlots = mutableMapOf<String, Int>()
            result.getOrNull()?.forEach { p ->
                if (Thread.currentThread().isInterrupted) return@execute
                if (prefs.getBoolean("man." + p.exe.path, true)) return@forEach
                val slot = runCatching { GameDrive.read(a.filesDir, p.exe).slot }.getOrNull()
                if (slot != null && slot > 0) privateSlots[p.exe.path] = slot
            }
            a.runOnUiThread {
                if (!resumed || revision != generation) return@runOnUiThread
                privateDrives = privateSlots
                entries = result.getOrDefault(emptyList())
                grid.adapter = Cards()
                val paths = entries.map { it.exe.path }
                if (paths.isNotEmpty()) {
                    place.mark?.restore(grid, paths, selected) ?: grid.setSelection(HomeLaunch.position(paths, selected))
                }
                empty.text = result.exceptionOrNull()?.let {
                    it.userText() + "\n" + t("Chạm để thử lại", "Tap to retry")
                } ?: t("Chọn “+ Thêm game” để mở thư mục hoặc tệp EXE\ntrên điện thoại hay ổ USB.",
                    "Choose “+ Add game” to select a folder or EXE\non your phone or USB drive.")
                empty.setOnClickListener { if (result.isFailure) refresh() else if (!resumeGame()) library.add() }
                caption()
                val key = pinned.take() ?: return@runOnUiThread
                if (result.isFailure || loading) return@runOnUiThread
                val game = PinnedGame.target(a, key, entries)
                if (game != null) {
                    place.mark = ScrollMark(game.exe.path, 0)
                    grid.setSelection(HomeLaunch.position(paths, game.exe.path))
                    open(game)
                }
                else toast(t("Không tìm thấy game. Kiểm tra ổ lưu trữ hoặc ghim lại từ kho.",
                    "Game unavailable. Check storage or pin it again from the library."))
            }
        }
    }

    private inner class Cards : BaseAdapter() {
        override fun getCount() = entries.size
        override fun getItem(i: Int) = entries[i]
        override fun getItemId(i: Int) = i.toLong()
        override fun getView(i: Int, old: View?, parent: ViewGroup): View {
            val card = old as? Card ?: Card()
            card.bind(entries[i])
            return card
        }
    }

    private inner class Card : LinearLayout(a) {
        private val art = ImageView(a)
        private val initial = text("", 32f, Look.TEXT, true).apply { gravity = Gravity.CENTER }
        private val name = text("", 16f, bold = true)
        private val mode = text("", 12f, Look.DIM)
        init {
            orientation = VERTICAL
            val r = dp(18).toFloat()
            background = Look.press(r, Look.round(Look.PANEL, r, Look.LINE))
            val frame = FrameLayout(a).apply {
                background = Look.round(0xff223539.toInt(), dp(12).toFloat())
                clipToOutline = true
                addView(initial, FrameLayout.LayoutParams(-1,-1))
                addView(art, FrameLayout.LayoutParams(-1,-1))
            }
            addView(frame, LayoutParams(-1, dp(92)).apply { setMargins(dp(8), dp(8), dp(8), 0) })
            addView(name, LayoutParams(-1, -2).apply { setMargins(dp(14), dp(10), dp(14), 0) })
            addView(mode, LayoutParams(-1, -2).apply { setMargins(dp(14), dp(3), dp(14), dp(14)) })
        }
        private fun show(bitmap: Bitmap) {
            initial.visibility = GONE
            art.scaleType = if (bitmap.width > bitmap.height) ImageView.ScaleType.CENTER_CROP else ImageView.ScaleType.FIT_CENTER
            art.setImageBitmap(bitmap)
        }
        fun bind(p: Program) {
            val path = p.exe.path
            name.text = p.name
            mode.text = if (path in privateDrives || prefs.getBoolean("man." + path, true)) t("▶  Chơi ngay", "▶  Play now")
                else t("↗  Cửa sổ", "↗  Windowed")
            initial.text = p.name.take(1).uppercase(Look.locale())
            initial.visibility = VISIBLE
            art.setImageDrawable(null)
            markPlayed(path == selected)
            tag = p
            cache.get(path)?.let { show(it); return }
            if (!resumed || loading || !images.active) return
            val generation = revision
            images.execute {
                val bitmap = Covers.picture(a, p, dp(92)) ?: return@execute
                a.runOnUiThread {
                    if (revision == generation && resumed) {
                        cache.put(path, bitmap)
                        if (tag === p) show(bitmap)
                    }
                }
            }
        }
    }

    private fun toast(message: String) = Toast.makeText(a, message, Toast.LENGTH_LONG).show()
    private fun resumeGame(): Boolean {
        if (departure.resumeGameIfRunning()) {
            if (!departure.leaving) {
                loading = false
                launch.clear()
                grid.isEnabled = true
                add.isEnabled = true
                worker.start()
                images.start()
                refresh()
            }
            return true
        }
        if (play.visibility == View.VISIBLE) {
            play.visibility = View.GONE
            add.visibility = View.VISIBLE
        }
        return false
    }

    private fun tools() {
        if (loading) return
        val items = arrayOf(t("Mở Desktop", "Open desktop"), t("Trình điều khiển mặc định", "Default driver mode"),
            t("Màn hình khởi động", "Start screen"), t("Ảnh bìa từ Steam", "Steam covers"), t("Quét lại kho", "Refresh library"),
            t("Chơi thử Beacon Bay · Direct3D 11", "Play Beacon Bay · Direct3D 11"))
        GlassDialog(a).setTitle(t("Công cụ", "Tools")).setItems(items) { _, i ->
            when (i) {
                0 -> if (!resumeGame()) a.startActivity(Intent(a, DesktopActivity::class.java))
                1 -> settings(null)
                2 -> choice(items[i], "home.desktop", t("Kho game", "Game library"), "Desktop")
                3 -> choice(items[i], "covers.online", t("Chỉ ảnh trên máy", "Local images only"),
                    t("Gửi tên game đã lọc để tìm bìa", "Send cleaned titles to search for covers"))
                4 -> refresh()
                5 -> demo()
            }
        }.show()
    }

    private fun demo() {
        if (!resumed || loading || resumeGame()) return
        quiet()
        worker.start()
        val generation = revision
        loading = true
        grid.isEnabled = false
        add.isEnabled = false
        status.text = t("Đang mở Beacon Bay…", "Opening Beacon Bay…")
        worker.execute {
            val result = runCatching {
                DemoGame.extract(a.filesDir, a.assets.open(DemoGame.ASSET).use { it.readBytes() })
            }
            a.runOnUiThread {
                if (!resumed || revision != generation) return@runOnUiThread
                loading = false
                grid.isEnabled = true
                add.isEnabled = true
                caption()
                result.onSuccess { open(it) }.onFailure { images.start(); refresh(); toast(it.userText()) }
            }
        }
    }

    private fun choice(title: String, key: String, first: String, second: String, default: Boolean = false) {
        GlassDialog(a).setTitle(title).setSingleChoiceItems(arrayOf(first, second),
            if (prefs.getBoolean(key, default)) 1 else 0) { dialog, index ->
            dialog.dismiss()
            prefs.edit().putBoolean(key, index == 1).apply()
            if (key.startsWith("man.")) refresh()
        }.show()
    }

    private fun options(p: Program) {
        selected = p.exe.path
        val key = "man." + p.exe.path
        val actions = arrayOf(t("Cấu hình game", "Game settings"), t("Cách mở", "Launch mode"),
            t("Quản lý game", "Manage game"), t("Ghim ra màn hình chính", "Pin to home screen"))
        GlassDialog(a).setTitle(p.name).setMessage(p.exe.path).setItems(actions) { _, i ->
            when (i) {
                0 -> settings(p)
                1 -> {
                    val slot = try { GameDrive.read(a.filesDir, p.exe).slot }
                        catch (e: Exception) { toast(e.userText()); return@setItems }
                    if (slot != 0) toast(t("PC riêng luôn chạy toàn màn hình.", "Private PCs always run full screen."))
                    else choice(actions[i], key, t("Cửa sổ Desktop", "Desktop window"), t("Toàn màn hình", "Full screen"), true)
                }
                2 -> library.manage(p)
                3 -> if (!PinnedGame.pin(a, p, cache.get(p.exe.path))) {
                    toast(t("Không thể ghim. Hãy mở game từ kho hoặc kiểm tra trình khởi chạy Android.",
                        "Unable to pin. Open the game from the library or check your Android launcher."))
                }
            }
        }.show()
    }
    private fun settings(p: Program?) {
        val list = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }
        val box = GlassDialog(a).setTitle(p?.name ?: t("Máy PC", "PC")).setView(list)
        if (p != null && p.exe.extension.equals("exe", true)) {
            var drive = runCatching { GameDrive.read(a.filesDir, p.exe) }.getOrNull()
            fun caption() = t("Môi trường", "Environment") + "  ·  " + (drive?.title() ?: t("Chọn lại", "Choose again")) + "  ›"
            lateinit var picker: TextView
            picker = button(caption()) {
                val options = GameDrive.SLOTS.map { GameDrive(it).title() }.toTypedArray()
                GlassDialog(a).setTitle(p.name).setMessage(t(
                    "PC riêng chạy toàn màn hình. Mỗi PC có ổ C và save riêng. Chọn cùng PC cho game và trình cài đặt.",
                    "Private PCs run full screen. Each PC has its own C drive and saves. Use the same PC for setup and play."))
                    .setSingleChoiceItems(options, drive?.slot ?: -1) { dialog, index ->
                        dialog.dismiss()
                        try {
                            val selected = GameDrive(index)
                            selected.save(a.filesDir, p.exe)
                            drive = selected
                            picker.text = caption()
                            refresh()
                        } catch (e: Exception) { toast(e.userText()) }
                    }.show()
            }
            list.addView(picker, LinearLayout.LayoutParams(-1, -2))
        }
        RuntimeSettings(list, p?.exe).show()
        box.setPositiveButton(t("Xong", "Done"), null).show()
    }

    private fun open(p: Program) {
        pinned.take()
        if (!resumed || loading || resumeGame()) return
        val ticket = launch.begin() ?: return
        quiet()
        if (p.exe.parentFile != a.filesDir.resolve("vigil-demo")) selected = p.exe.path
        loading = true
        grid.isEnabled = false
        add.isEnabled = false
        status.text = t("Đang kiểm tra game…", "Checking game…")
        fun abort() {
            launch.clear(ticket)
            worker.start()
            images.start()
            environment = null
            loading = false
            grid.isEnabled = true
            add.isEnabled = true
            caption()
            refresh()
        }
        val desktop = { GameDeparture.idle() }
        val key = "man." + p.exe.path
        val full = if (prefs.contains(key)) prefs.getBoolean(key, true) else null
        val drive = try { GameDrive.read(a.filesDir, p.exe) } catch (e: Exception) {
            abort(); toast(e.userText()); return
        }
        fun blocked(): Boolean {
            if (HomeLaunch.route(drive.slot, full, desktop()) != HomeLaunch.Route.RETURN_TO_DESK) return false
            abort()
            if (GameDeparture.fileWrites > 0) { departure.blocked(); return true }
            GlassDialog(a).setTitle(t("Desktop đang hoạt động", "Desktop is active"))
                .setMessage(t("Đóng các chương trình trên Desktop trước khi chơi toàn màn hình.",
                    "Close desktop programs before starting a full-screen game."))
                .setPositiveButton(t("Về Desktop", "Return to desktop")) { _, _ ->
                    a.startActivity(Intent(a, DesktopActivity::class.java))
                }.setNegativeButton(t("Huỷ", "Cancel"), null).show()
            return true
        }
        if (blocked()) return
        fun send(intent: Intent) {
            if (!launch.claim(ticket)) return
            if (p.exe.parentFile != a.filesDir.resolve("vigil-demo"))
                prefs.edit().putString("home.last", p.exe.path).apply()
            try {
                if (intent.hasExtra(DesktopActivity.RUN)) a.startActivity(intent)
                else if (!departure.launch(intent)) { abort(); departure.blocked() }
            } catch (e: Exception) { abort(); toast(e.userText()) }
        }
        if (HomeLaunch.route(drive.slot, full, true) == HomeLaunch.Route.WINDOW) {
            // Desktop performs the normal dependency check once in its own activity.
            send(Intent(a, DesktopActivity::class.java).putExtra(DesktopActivity.RUN, p.exe.path)
                .putExtra(DesktopActivity.WINDOW_TITLE, p.name).putExtra(PlayActivity.ARGS, p.args.toTypedArray()))
            return
        }
        val ui = EnvironmentUi(a, { resumed && launch.pending(ticket) }, ::abort)
        environment = ui
        ui.open(p, drive) ready@ { ready ->
            if (blocked() || resumeGame()) return@ready
            try {
                val intent = Launch.intent(a, ready.exe, ready.args, ready.driverMask, driveSlot = ready.driveSlot)
                if (PerformanceReports.enabled(a)) intent.putExtra(PerformanceReports.TITLE, ready.name)
                send(intent)
            } catch (e: Exception) { abort(); toast(e.userText()) }
        }
    }
}
