package com.vigil.engine

import android.annotation.SuppressLint
import android.app.Activity
import android.app.ActivityManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Outline
import android.graphics.Typeface
import android.graphics.drawable.ColorDrawable
import android.os.Build
import android.os.Bundle
import android.text.Editable
import android.text.InputType
import android.text.TextUtils
import android.text.TextWatcher
import android.util.LruCache
import android.view.Gravity
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.PixelCopy
import android.view.SurfaceHolder
import android.view.VelocityTracker
import android.view.View
import android.view.ViewConfiguration
import android.view.ViewGroup
import android.view.ViewOutlineProvider
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import android.view.inputmethod.InputMethodManager
import android.widget.AbsListView
import android.widget.BaseAdapter
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.GridView
import android.widget.HorizontalScrollView
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.ScrollView
import android.widget.Switch
import android.widget.TextView
import android.widget.Toast
import com.vigil.engine.Look.t
import java.io.File
import java.io.IOException
import java.util.Calendar
import kotlin.concurrent.thread
import kotlin.math.abs
import kotlin.math.roundToInt

/** Một máy Windows: màn hình nền, thanh dưới, Start, Tệp. Tiến trình :desk giữ mặt bàn chung; mỗi chương trình là một tiến trình riêng, cửa sổ của chúng cùng hiện ở đây. */
@SuppressLint("SetTextI18n", "ClickableViewAccessibility")
class DesktopActivity : Activity(), SurfaceHolder.Callback, Engine.Listener {
    companion object {
        internal const val WINDOW_TITLE = "com.vigil.engine.windowTitle"
        const val RUN = "run"                       // mở luôn EXE này
        private const val FRONT = 0; private const val SMALL = 1; private const val FULL = 2; private const val CLOSE = 3; private const val KILL = 4; private const val PLACE = 5; private const val HOLD = 6; private const val FREE = 7
        // Fixed-size PC launchers often need 720 px plus a title bar. The
        // 640 px preset can put their bottom row completely off screen.
        // Only change the fallback. Keep saved sizes and standalone games.
        private fun desktopPreset(c: Context) = Store.prefs(c).getInt("ban.co", 2).coerceIn(0, 2)
        /** Màn hình ảo cùng tỉ lệ với máy, chiều cao theo cỡ người dùng chọn. */
        fun size(c: Context, percent: Int = Store.renderRatio(Store.optString(c))): String {
            val base = Store.wide(c, intArrayOf(540, 640, 800)[desktopPreset(c)])
            return Store.renderSize(base, percent)
        }
    }
    private class Win(val h: Int, val pid: Int, val state: Int, val l: Int, val t: Int, val r: Int, val b: Int, val title: String) { val active get() = state and 1 != 0; val small get() = state and 2 != 0; val full get() = state and 4 != 0 }

    private lateinit var box: FrameLayout; private lateinit var screen: ScreenView; private lateinit var wall: WallView
    private lateinit var dock: FrameLayout; private lateinit var strip: DockView; private lateinit var bar: LinearLayout; private lateinit var start: Glyph; private lateinit var handle: View
    internal lateinit var scene: Scene
        private set
    private lateinit var widgets: LinearLayout; private lateinit var front: TextView; private lateinit var hint: TextView; private lateinit var stats: Rings
    private val overlays = DesktopOverlays<View> { screen.releaseHardware() }
    private var floating by overlays::menu
    private var sheet by overlays::sheet
    private var paperOf: Bitmap? = null
    private lateinit var icons: GridView
    private var sheetName = ""; private var sheetBack: (() -> Unit)? = null; private var plate: Morph? = null
    private val leavingPlates = HashMap<String, Triple<Morph, View, (() -> Unit)?>>()   // tấm đang thu về, còn gọi lại được
    private val spots = HashMap<String, ImageView>()        // biểu tượng trên Dock theo khoá: nơi các tấm bung ra và thu về
    private val waits = HashMap<Int, Morph>(); private val looks = HashMap<Int, Bitmap>(); private val places = HashMap<String, android.graphics.RectF>(); private val coming = HashMap<Int, Morph>()
    private var wide = 1280; private var high = 640; private var open = false; @Volatile private var dead = false; private var ready = false
    private var wins = listOf<Win>(); private var programs = listOf<Program>(); private val owner = HashMap<Int, Program>()
    private var dockShown = true; private var pinned = false        // pinned: người dùng vừa kéo thanh lên
    private var launchingWindow = 0
    private val departure = GameDeparture(this, ::quiet)
    private val launch = HomeLaunch()
    private var environment: EnvironmentUi? = null
    private lateinit var place: ReturnPlace
    private var pageList: AbsListView? = null
    private var fileDir: File? = null
    private var search: EditText? = null
    private val worker = UiWork(2)
    private val images = UiWork()
    private val monitor = Object()
    @Volatile private var watchTurn = 0
    @Volatile private var watching = false
    private var listening = false

    private fun remember() {
        place.page = if (sheet == null) "" else sheetName
        place.detail = when (place.page) {
            "start" -> search?.text?.toString().orEmpty()
            "files" -> fileDir?.path.orEmpty()
            else -> ""
        }
        val list = pageList ?: icons
        val path = when (val top = list.getItemAtPosition(list.firstVisiblePosition)) {
            is Program -> top.exe.path
            is File -> top.path
            else -> null
        }
        ScrollMark.capture(list, path)?.let { place.mark = it }
    }

    private fun restoreList(list: AbsListView, paths: List<String>) {
        if (paths.isEmpty() || list !== (pageList ?: icons)) return
        val mark = place.mark
        if (mark != null) mark.restore(list, paths, place.selected)
        else if (place.selected in paths) list.setSelection(paths.indexOf(place.selected))
        place.mark = null
    }

    private fun restorePage() {
        if (dead || released || sheet != null) return
        when (place.page) {
            "library" -> openLibrary()
            "start" -> openStart()
            "files" -> if (place.detail.isNotEmpty()) openFiles(File(place.detail))
        }
    }
    @Volatile private var epoch = 0
    private var released = false
    private val library = LibraryUi(this, ::loadCover) {
        if (!worker.active) return@LibraryUi
        epoch++
        pics.evictAll()
        dockKey = ""
        worker.execute { reload() }
        if (sheet == null || sheetName != "library") openLibrary()
    }
    internal fun loadCover(p: Program) {
        val job = images.job
        images.execute {
            try {
                Covers.download(this, p, job) {
                    runOnUiThread {
                        if (!dead && !released && images.active && images.job === job) {
                            epoch++
                            pics.evictAll()
                            dockKey = ""
                            worker.execute { reload() }
                        }
                    }
                }
            } catch (_: Exception) { } // Vẫn dùng được biểu tượng EXE khi mất mạng.
        }
    }
    private val pics = object : LruCache<String, Bitmap>(3 shl 20) { override fun sizeOf(k: String, v: Bitmap) = v.byteCount }

    private fun dp(v: Number) = (v.toFloat() * resources.displayMetrics.density).roundToInt()
    private fun toast(s: String) = Toast.makeText(this, s, Toast.LENGTH_LONG).show()
    private fun text(s: String, size: Float = 14f, color: Int = Look.TEXT, bold: Boolean = false) = TextView(this).apply { text = s; textSize = size; setTextColor(color); if (bold) typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL) }
    private var openingProgram = false
    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        if (state != null || intent.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0) {
            intent.removeExtra(RUN)
        }
        openingProgram = intent.hasExtra(RUN)
        Look.initLanguage(this)
        library.restore(state)
        place = ReturnPlace(state)
        Engine.listener = this
        Regex("(\\d+)x(\\d+)").matchEntire(android.system.Os.getenv("VIGIL_SCREEN") ?: size(this))?.let { wide = it.groupValues[1].toInt(); high = it.groupValues[2].toInt() }
        window.attributes = window.attributes.apply { layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES }
        // SurfaceView đục lỗ trên lớp giao diện. Nền do WallView vẽ khi chưa có cửa sổ.
        window.setBackgroundDrawable(null)
        box = FrameLayout(this)
        screen = ScreenView(this, wide, high); screen.visibility = View.INVISIBLE; screen.holder.addCallback(this)
        val touch = View(this).apply { setOnTouchListener { _, e -> onScreen(e) } }
        wall = WallView(this); scene = Scene(box)
        icons = GridView(this).apply { // như macOS: xếp từ góc phải trên
            numColumns = GridView.AUTO_FIT; columnWidth = dp(92); stretchMode = GridView.NO_STRETCH; selector = ColorDrawable(0); isVerticalScrollBarEnabled = false
            setPadding(0, dp(44), dp(20), dp(84)); clipToPadding = false; verticalSpacing = dp(6)
        }
        box.addView(screen, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER)); box.addView(touch, FrameLayout.LayoutParams(-1, -1))
        box.addView(wall, FrameLayout.LayoutParams(-1, -1)); box.addView(icons, FrameLayout.LayoutParams(-1, -1, Gravity.RIGHT))
        makeWidgets(); makeBar(); makeDock()
        setContentView(box)
        icons.post { icons.layoutParams = icons.layoutParams.apply { width = dp(92) * 5 + dp(20) } }
        if (state == null && intent.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY == 0 && !Store.prefs(this).getBoolean("intro.pc", false)) box.addView(BootView(this, { spot() }) { boot -> box.removeView(boot) }, FrameLayout.LayoutParams(-1, -1)) else ready = true
        if (state != null) box.addOnLayoutChangeListener(object : View.OnLayoutChangeListener {
            override fun onLayoutChange(v: View, l: Int, t: Int, r: Int, b: Int, ol: Int, ot: Int, or: Int, ob: Int) {
                if (r <= l || b <= t) return
                v.removeOnLayoutChangeListener(this)
                v.post { restorePage() }
            }
        })
        if (state == null && intent.hasExtra(RUN)) screen.visibility = View.VISIBLE
        if (!ready) worker.execute { reload() }
    }
    private fun BootView(c: Context, home: () -> FloatArray?, done: (View) -> Unit): View { lateinit var v: BootView; v = com.vigil.engine.BootView(c, home) { box.post { done(v); ready = true; if (!dead && host == null && !intent.hasExtra(RUN)) library.welcome() } }; return v }
    private fun spot(): FloatArray? { if (start.width == 0) return null; val a = IntArray(2); val b = IntArray(2); start.getLocationInWindow(a); box.getLocationInWindow(b); return floatArrayOf(a[0] - b[0] + start.width / 2f, a[1] - b[1] + start.height / 2f, minOf(start.width, start.height).toFloat()) }
    @Synchronized private fun reload() {
        val job = worker.job
        if (!worker.active || Thread.currentThread().isInterrupted) return
        val p = try { Programs.find(this) } catch (e: Exception) {
            runOnUiThread { if (!dead && worker.active && job === worker.job) toast(t("Không đọc được kho game", "Cannot read game library") + " · " + e.userText()) }
            return
        }
        runOnUiThread {
            if (!dead && !released && worker.active && worker.job === job) {
                programs = p
                if (sheet != null && pageList?.childCount != 0 && place.mark == null) remember()
                val visible = p.take(15)
                icons.adapter = Tiles(visible, dp(54))
                if (place.page.isEmpty()) restoreList(icons, visible.map { it.exe.path })
                fillDock()
                (sheet?.tag as? Runnable)?.run()
            }
        }
    }
    override fun onSaveInstanceState(out: Bundle) { super.onSaveInstanceState(out)
        library.save(out)
        if (!released) remember()
        place.save(out)
        out.putBoolean("libraryOpen", place.page == "library")
        departure.saved()
    }
    @Deprecated("Activity result")
    override fun onActivityResult(code: Int, result: Int, data: Intent?) {
        super.onActivityResult(code, result, data)
        if (result == RESULT_OK) {
            val uri = data?.data ?: data?.clipData?.takeIf { it.itemCount > 0 }?.getItemAt(0)?.uri
            if (uri == null) toast(t("Trình chọn không trả về đường dẫn", "Picker returned no location"))
            else library.result(code, uri)
        }
    }

    // ---- mặt vẽ và danh sách cửa sổ ----
    override fun surfaceCreated(h: SurfaceHolder) {}
    override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, k: Int) {
        Engine.surface(h.surface)
        if (open) return
        android.system.Os.setenv("VIGIL_KHUNG", "${dp(36) * high / maxOf(1, k)}", true) // chừa thanh menu, cửa sổ dùng khung sáng
        val r = Engine.deskOpen(Store.root(this).path, Store.tmp(this).path, File(Store.results(this), "nhat-ky-ban.txt").path)
        if (r != 0 && r != -1) { pendingWindow = null; screen.visibility = View.INVISIBLE; toast("Windows: " + EngineText.failure(r)); return }
        open = true
        try { startForegroundService(Intent(this, DeskKeep::class.java)) } catch (_: IllegalStateException) { }
        papered()
        pendingWindow?.let { pendingWindow = null; window(it.first, it.second) }
        thread(name = "vigil-cua-so", isDaemon = true) {
            var seen = -1
            var turn = -1
            while (true) {
                synchronized(monitor) {
                    while (!dead && !watching) monitor.wait()
                    if (dead) return@thread
                }
                if (turn != watchTurn) {
                    turn = watchTurn
                    seen = -1
                }
                val request = turn
                val changed = Engine.deskWait(seen, 60_000)
                if (!watching || request != watchTurn) continue
                if (changed == seen) continue
                seen = changed
                val rows = windowRows()
                runOnUiThread { if (!dead && watching && request == watchTurn) show(rows) }
                Thread.sleep(70)                    // gộp những lần đổi dồn dập
            }
        }
        openRequestedWindow(intent)
    }
    override fun surfaceDestroyed(h: SurfaceHolder) = Engine.surface(null)
    override fun rumble(pad: Int, low: Int, high: Int) {}
    override fun renew() {}
    @Volatile private var paperVersion = 0
    private var paperSoft: Bitmap? = null
    private fun paper() {
        val version = ++paperVersion
        val w = wide
        val h = high
        worker.execute {
            if (version != paperVersion) return@execute
            val b = Wall.make(w, h) ?: return@execute
            if (version != paperVersion) return@execute
            val blur = Scene.blur(b)
            runOnUiThread {
                if (dead || released || version != paperVersion) return@runOnUiThread
                paperOf = b
                paperSoft = blur
                wall.picture = b
                if (wins.none { !it.small }) scene.set(b, blur)
                papered()
            }
        }
    }
    private val wallLock = Any()
    private fun papered() {
        if (!open) return
        val b = paperOf
        val version = paperVersion
        worker.execute {
            synchronized(wallLock) {
                if (version != paperVersion) return@execute
                if (b == null) Engine.deskWall(null, 0, 0)
                else {
                    val px = IntArray(b.width * b.height)
                    b.getPixels(px, 0, b.width, 0, 0, b.width, b.height)
                    Engine.deskWall(px, b.width, b.height)
                }
            }
        }
    }

    /** Kính nằm trên cửa sổ Windows thì phải thấy cửa sổ đó: chụp nhỏ mặt vẽ, chỉ khi có kính đang hiện. */
    private val peek = object : Runnable {
        private var pending: Core.Job? = null
        override fun run() {
            box.removeCallbacks(this)
            val job = worker.job
            if (!watching || dead || !shown || !worker.active || pending === job || !screen.isAttachedToWindow ||
                !screen.holder.surface.isValid || wins.none { !it.small } ||
                !(dockShown || sheet != null || floating != null)) return
            pending = job
            val image = Bitmap.createBitmap(708, maxOf(1, 708 * high / wide), Bitmap.Config.ARGB_8888)
            try {
                PixelCopy.request(screen, image, { result ->
                    if (pending !== job) return@request
                    if (result != PixelCopy.SUCCESS || !watching || worker.job !== job) {
                        pending = null
                        return@request
                    }
                    worker.execute {
                        val blur = Scene.blur(image)
                        runOnUiThread {
                            if (pending === job) pending = null
                            if (watching && worker.job === job && wins.any { !it.small }) scene.set(image, blur)
                        }
                    }
                }, android.os.Handler(mainLooper))
            } catch (_: IllegalArgumentException) { pending = null }
        }
    }
    private var shown = false
    private var plugged: (() -> Unit)? = null
    private val plug = object : BroadcastReceiver() { override fun onReceive(c: Context?, i: Intent?) { plugged?.invoke() } }
    private val minute = object : BroadcastReceiver() { override fun onReceive(c: Context?, i: Intent?) = tick() }
    private var clock: TextView? = null; private var bigTime: TextView? = null; private var bigDay: TextView? = null
    private fun tick() {
        val day = java.text.SimpleDateFormat(android.text.format.DateFormat.getBestDateTimePattern(Look.locale(), "EEEdMMM"), Look.locale()).format(Calendar.getInstance().time)
        clock?.text = "$day   ${now()}"; bigTime?.text = now(); bigDay?.text = java.text.SimpleDateFormat(android.text.format.DateFormat.getBestDateTimePattern(Look.locale(), "EEEEdMMMM"), Look.locale()).format(Calendar.getInstance().time).replaceFirstChar { it.titlecase() }
        stats.read(this)
    }
    private fun now(): String = android.text.format.DateFormat.getTimeFormat(this).format(System.currentTimeMillis())

    private fun windowRows() = Engine.deskRows()?.toString(Charsets.UTF_8)?.lines()?.mapNotNull { val f = it.split('\t', limit = 8); if (f.size < 8) null else Win(f[0].toLong().toInt(), f[1].toInt(), f[2].toInt(), f[3].toInt(), f[4].toInt(), f[5].toInt(), f[6].toInt(), f[7]) } ?: emptyList()

    private fun refreshWindows() {
        if (!open) return
        val turn = watchTurn
        worker.execute {
            val rows = windowRows()
            runOnUiThread { if (watching && turn == watchTurn && !dead) show(rows) }
        }
    }

    private fun show(next: List<Win>) {
        val had = wins; wins = next; if (released) return; fly(had, next)
        val any = next.any { !it.small }
        if (any != had.any { !it.small }) for (v in listOf(wall, icons, widgets)) { // cửa sổ đầu tiên hiện: nhường chỗ cho ảnh ghép
            v.animate().cancel()
            if (any) v.animate().alpha(0f).setDuration(160).setInterpolator(Look.OUT).withEndAction { v.visibility = View.INVISIBLE } else { v.visibility = View.VISIBLE; v.animate().alpha(1f).setDuration(200).setInterpolator(Look.OUT).withEndAction(null) }
        }
        if (!any) pinned = false
        val order = next.sortedBy { w -> had.indexOfFirst { it.h == w.h }.let { if (it < 0) 999 else taskOrder.indexOf(w.h).let { k -> if (k < 0) 998 else k } } }
        taskOrder = order.map { it.h }
        front.text = next.firstOrNull { it.active && !it.small }?.title ?: "Vigil"
        fillDock()
        if (!any) paperOf?.let { p -> paperSoft?.let { q -> scene.set(p, q) } } else box.post(peek)
        settle()
    }
    private var taskOrder = listOf<Int>()
    private fun keyOf(w: Win) = owner[w.pid]?.exe?.path ?: "w:${w.h}"
    private fun area(w: Win): android.graphics.RectF { val k = screen.width.toFloat() / wide; val q = screen.height.toFloat() / high; return android.graphics.RectF(screen.left + w.l * k, screen.top + w.t * q, screen.left + w.r * k, screen.top + w.b * q) }
    private fun look(w: Win): Bitmap? { val aw = w.r - w.l; val ah = w.b - w.t; if (aw < 8 || ah < 8) return null; val pw = minOf(aw, 560); val ph = maxOf(1, ah * pw / aw); val px = IntArray(pw * ph); return if (Engine.deskThumb(w.h, px, pw, ph)) Bitmap.createBitmap(px, pw, ph, Bitmap.Config.ARGB_8888) else null }
    private fun card(w: Win, pic: Bitmap): Morph { // ảnh của một cửa sổ, đi giữa chỗ của nó và biểu tượng trên Dock
        val r = area(w); val v = ImageView(this).apply { setImageBitmap(pic); scaleType = ImageView.ScaleType.FIT_XY; elevation = dp(16).toFloat() }; val key = keyOf(w)
        box.addView(v, box.indexOfChild(dock), FrameLayout.LayoutParams(maxOf(1, r.width().roundToInt()), maxOf(1, r.height().roundToInt())).apply { leftMargin = r.left.roundToInt(); topMargin = r.top.roundToInt(); rightMargin = -box.width; bottomMargin = -box.height })
        return Morph(box, v, r, if (w.full) 0f else 10f * screen.height / high, null, pics.get(key), { spots[key] })
    }
    /** So danh sách cũ và mới: cửa sổ vừa hiện, vừa thu nhỏ hay vừa đóng thì cho nó bay đúng đường. */
    private fun fly(had: List<Win>, next: List<Win>) {
        for (w in next) if (!w.small && w.r > w.l) {
            if (owner[w.pid] != null) places[keyOf(w)] = area(w)
            waits.remove(w.pid)?.let { m -> m.aim(area(w)) { Engine.deskDo(w.pid, FREE, 0, 0, 0, 0); box.postDelayed({ m.fade() }, 40) } }
            coming.remove(w.h)?.let { m -> box.postDelayed({ m.fade() }, 60) }
        }
        for (w in had) if (!w.small && w.r > w.l && next.firstOrNull { it.h == w.h }?.small != false) {
            if (coming.containsKey(w.h)) continue
            val pic = (if (next.any { it.h == w.h }) look(w) else null) ?: looks[w.h] ?: continue
            card(w, pic).apply { settled(); close() }
        }
        looks.keys.retainAll(next.map { it.h }.toSet())
    }
    private fun raise(w: Win) { // cửa sổ đang thu nhỏ: ảnh bung ra trước, tới nơi thì cửa sổ thật thế chỗ
        val pic = if (w.small) look(w) ?: looks[w.h] else null
        if (pic == null || coming.containsKey(w.h)) { Engine.deskDo(w.h, FRONT, 0, 0, 0, 0); return }
        val m = card(w, pic); coming[w.h] = m; m.open(); box.postDelayed({ Engine.deskDo(w.h, FRONT, 0, 0, 0, 0) }, 230); box.postDelayed({ if (coming.remove(w.h) != null) m.fade() }, 1500)
    }
    private fun settle() { // thanh dưới tự ẩn khi có cửa sổ nằm dưới nó
        val top = high - dp(76) * high / maxOf(1, box.height)
        val covered = wins.any { !it.small && (it.b > top && it.r > wide / 5 && it.l < wide * 4 / 5) }
        dockTo((!covered || pinned || sheetName == "start" && sheet != null) && (sheet == null || sheetName == "start"))
        barTo((sheet == null || sheetName != "start") && (pinned || wins.none { !it.small && it.t < dp(30) * high / maxOf(1, box.height) && it.r - it.l > wide / 2 }))
    }
    private var barShown = true
    private fun barTo(on: Boolean) { if (on == barShown) return; barShown = on; bar.animate().translationY(if (on) 0f else -bar.height.toFloat()).alpha(if (on) 1f else 0f).setDuration(if (on) 240 else 180).setInterpolator(Look.OUT) }
    private val slide by lazy { Spring(dock, .36f) { dock.translationY = it } }
    private fun dockTo(on: Boolean) {
        if (on == dockShown) return
        dockShown = on
        val far = dock.height + dp(30).toFloat(); slide.go(if (on) 0f else far)
        if (on) box.post(peek)
        handle.animate().alpha(if (on) 0f else 1f).setDuration(160); handle.isClickable = !on; handle.visibility = if (sheet != null && !on) View.INVISIBLE else View.VISIBLE
    }
    private fun picture(w: Win, view: ImageView) { val p = owner[w.pid]; if (p != null) icon(p, view) else view.setImageBitmap(Tile.letter(w.title, dp(56))) }
    private fun icon(p: Program, view: ImageView) {
        if (released || dead || !images.active) return
        val gen = epoch
        val key = if (p.library) "library:" + p.exe.path else p.exe.path
        view.tag = key
        val had = pics.get(key); if (had != null) { view.setImageBitmap(had); return }
        view.setImageDrawable(null)
        val ref = java.lang.ref.WeakReference(view)
        images.execute {
            if (gen != epoch || ref.get() == null) return@execute
            val size = dp(64).coerceAtMost(384)
            val b = pics.get(key) ?: Covers.picture(this, p, size)?.let { Tile.plate(it, size) } ?: Tile.letter(p.name, size)
            runOnUiThread {
                val target = ref.get() ?: return@runOnUiThread
                if (!released && !dead && epoch == gen && target.tag == key) {
                    if (shown) pics.put(key, b)
                    target.setImageBitmap(b)
                }
            }
        }
    }

    // ---- widget và thanh menu ----
    private fun shade(v: TextView) = v.apply { setShadowLayer(dp(3).toFloat(), 0f, dp(.7f).toFloat().coerceAtLeast(1f), 0x73000000) }
    private fun makeWidgets() {
        widgets = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; clipChildren = false; clipToPadding = false; setPadding(dp(36), dp(48), dp(20), dp(20)) }
        bigTime = text(now(), 54f).apply { typeface = Typeface.create("sans-serif-light", Typeface.NORMAL); letterSpacing = -.03f; includeFontPadding = false; fontFeatureSettings = "tnum" }
        bigDay = text("", 14f, 0xE6FFFFFF.toInt(), true)
        widgets.addView(LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER_VERTICAL; setPadding(dp(20), 0, dp(20), 0); Glass.on(this, scene, dp(26).toFloat(), 0x2E0C1626, .12f); addView(bigDay); addView(bigTime, LinearLayout.LayoutParams(-2, -2).apply { topMargin = dp(4) }) }, LinearLayout.LayoutParams(dp(236), dp(116)))
        stats = Rings(this); Glass.on(stats, scene, dp(26).toFloat(), 0x2E0C1626, .12f)
        widgets.addView(stats, LinearLayout.LayoutParams(dp(236), dp(92)).apply { topMargin = dp(12) })
        box.addView(widgets, FrameLayout.LayoutParams(-2, -2))
    }
    private fun makeBar() { // thanh menu: dấu Vigil, chương trình đang dùng, bên phải là bàn phím, tìm và giờ
        bar = LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(dp(30), 0, dp(30), 0); background = android.graphics.drawable.GradientDrawable(android.graphics.drawable.GradientDrawable.Orientation.TOP_BOTTOM, intArrayOf(0x59000000, 0)) }
        start = Glyph(this, Glyph.Kind.START, "Vigil").apply { setOnClickListener { menu(start, null, listOf(t("Về máy này", "About this PC") to { openSettings() }, t("Cài đặt", "Settings") to { openSettings() }, t("Ứng dụng", "Apps") to { openStart() }), t("Tắt máy", "Shut down") to { shutDown() }) } }
        front = shade(text("Vigil", 13.5f, Look.TEXT, true)).apply { gravity = Gravity.CENTER_VERTICAL; maxLines = 1; maxWidth = dp(220); ellipsize = TextUtils.TruncateAt.END; setPadding(dp(8), 0, dp(12), 0); background = Look.press(dp(8).toFloat()); setOnClickListener { wins.firstOrNull { it.active && !it.small }?.let { windowMenu(front, it) } } }
        fun word(s: String, act: (View) -> Unit) = shade(text(s, 13.5f)).apply { gravity = Gravity.CENTER; setPadding(dp(11), 0, dp(11), 0); background = Look.press(dp(8).toFloat()); setOnClickListener { act(this) } }
        bar.addView(start, LinearLayout.LayoutParams(dp(36), -1)); bar.addView(front, LinearLayout.LayoutParams(-2, -1))
        bar.addView(word(t("Tệp", "Files")) { openFiles(Store.root(this)) }, LinearLayout.LayoutParams(-2, -1)); bar.addView(word(t("Cửa sổ", "Window")) { at -> if (wins.isEmpty()) toast(t("Chưa có cửa sổ nào", "No open windows")) else menu(at, null, wins.take(6).map { w -> w.title.ifEmpty { "?" } to { raise(w) } } + (t("Xem tất cả", "Show all") to { openWindows() })) }, LinearLayout.LayoutParams(-2, -1))
        bar.addView(View(this), LinearLayout.LayoutParams(0, 1, 1f))
        bar.addView(Glyph(this, Glyph.Kind.KEYS, t("Bàn phím", "Keyboard")).apply { setOnClickListener { screen.requestFocus(); getSystemService(InputMethodManager::class.java).showSoftInput(screen, 0) } }, LinearLayout.LayoutParams(dp(42), -1))
        bar.addView(Glyph(this, Glyph.Kind.FIND, t("Tìm", "Search")).apply { setOnClickListener { openStart() } }, LinearLayout.LayoutParams(dp(42), -1))
        clock = shade(text("", 13.5f, Look.TEXT, true)).apply { gravity = Gravity.CENTER; setPadding(dp(8), 0, 0, 0); fontFeatureSettings = "tnum" }; bar.addView(clock, LinearLayout.LayoutParams(-2, -1))
        box.addView(bar, FrameLayout.LayoutParams(-1, dp(36), Gravity.TOP))
    }

    // ---- thanh dưới ----
    private fun makeDock() {
        strip = DockView(this); strip.glass = Glass.on(strip, scene, dp(24).toFloat(), 0x2EFFFFFF, .18f, 1.15f); strip.clipToOutline = false // biểu tượng phồng ra ngoài kính
        dock = FrameLayout(this).apply { clipChildren = false; clipToPadding = false; elevation = dp(6).toFloat(); outlineProvider = null; addView(strip, FrameLayout.LayoutParams(-2, -2)) }
        box.clipChildren = false
        box.addView(dock, FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply { bottomMargin = dp(10) })
        hint = text("", 13f, Look.TEXT, true).apply { visibility = View.INVISIBLE; maxLines = 1; setPadding(dp(12), dp(5), dp(12), dp(5)); Glass.on(this, scene, dp(14).toFloat(), 0x80101722.toInt(), 0f, .6f, 20f) }; box.addView(hint, FrameLayout.LayoutParams(-2, -2))
        strip.named = { v, s -> if (v == null) hint.visibility = View.INVISIBLE else { hint.text = s; hint.measure(0, 0); val a = IntArray(2); val b = IntArray(2); strip.getLocationInWindow(a); box.getLocationInWindow(b); hint.translationX = a[0] - b[0] + v.left + v.width / 2f + v.translationX - hint.measuredWidth / 2f; hint.translationY = a[1] - b[1] - dp(58).toFloat(); hint.visibility = View.VISIBLE } }
        fillDock()
        handle = object : View(this) { private val p = android.graphics.Paint(1); override fun onDraw(c: Canvas) { p.color = 0x99000000.toInt(); val x = width / 2f; val y = height - dp(9).toFloat(); c.drawRoundRect(x - dp(29), y - dp(3.5), x + dp(29), y + dp(3.5), dp(4).toFloat(), dp(4).toFloat(), p); p.color = 0xE6ECEEEE.toInt(); c.drawRoundRect(x - dp(28), y - dp(2.5), x + dp(28), y + dp(2.5), dp(3).toFloat(), dp(3).toFloat(), p) } }
        handle.alpha = 0f; handle.contentDescription = t("Hiện thanh dưới", "Show dock")
        handle.setOnTouchListener(object : View.OnTouchListener { // thanh bám ngón tay; vuốt quá nửa màn hình thì mở luôn Start
            var y0 = 0f; var speed: VelocityTracker? = null
            override fun onTouch(v: View, e: MotionEvent): Boolean {
                if (dockShown && speed == null) return false
                val away = dock.height + dp(30).toFloat()
                when (e.actionMasked) {
                    MotionEvent.ACTION_DOWN -> { y0 = e.rawY; speed = VelocityTracker.obtain() }
                    MotionEvent.ACTION_MOVE -> slide.jump((away - (y0 - e.rawY)).let { if (it < 0) it * .25f else minOf(it, away) })
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                        speed?.computeCurrentVelocity(1000); val go = y0 - e.rawY; val fast = -(speed?.yVelocity ?: 0f); speed?.recycle(); speed = null
                        val tap = abs(go) < ViewConfiguration.get(this@DesktopActivity).scaledTouchSlop
                        dockShown = false; pinned = e.actionMasked == MotionEvent.ACTION_UP && (tap || go > away * .4f || fast > dp(400))
                        if (pinned) dockTo(true) else { dockShown = true; dockTo(false) }
                        if (pinned && go > box.height * .45f) openStart()
                    }
                }
                speed?.addMovement(e)
                return true
            }
        })
        // The visible grip is 58 dp. A much wider transparent target took
        // clicks meant for launcher buttons near the bottom of the desktop.
        box.addView(handle, FrameLayout.LayoutParams(dp(88), dp(28), Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL))
    }
    private var dockKey = ""
    private fun fillDock() {
        val pins = programs.take(4); val order = taskOrder.mapNotNull { h -> wins.firstOrNull { it.h == h } }
        val key = pins.joinToString { it.exe.path } + order.joinToString { "${it.h}.${it.state}.${it.title}" }; if (key == dockKey && dockKey.isNotEmpty()) return
        dockKey = key; spots.clear()
        fun view(name: String, on: Int, set: (ImageView) -> Unit) = FrameLayout(this).apply { contentDescription = name; clipChildren = false; addView(ImageView(context).also(set), FrameLayout.LayoutParams(-1, -1)); if (on > 0) addView(View(context).apply { background = Look.round(if (on == 2) -1 else 0x99FFFFFF.toInt(), dp(2).toFloat()) }, FrameLayout.LayoutParams(dp(4), dp(4), Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply { bottomMargin = -dp(6) }) }
        fun own(k: Tile.Kind, name: String, act: () -> Unit) = DockView.Item(view(name, 0) { spots["own:$k"] = it; it.setImageBitmap(pics.get("own:$k") ?: Tile.own(k, dp(64)).also { b -> pics.put("own:$k", b) }) }, act, null)
        fun flip(w: Win) { if (w.active && !w.small) Engine.deskDo(w.h, SMALL, 0, 0, 0, 0) else raise(w); pinned = false; closeSheet() }
        val left = order.toMutableList(); val out = ArrayList<DockView.Item>()
        out.add(own(Tile.Kind.APPS, t("Ứng dụng", "Apps")) { if (sheet != null && sheetName == "start") closeSheet() else openStart() })
        out.add(own(Tile.Kind.FILES, t("Tệp", "Files")) { openFiles(Store.root(this)) })
        out.add(own(Tile.Kind.SHOP, t("Kho game", "Game library")) { if (host != null) openHost("library") else openLibrary() })
        out.add(own(Tile.Kind.GEAR, t("Cài đặt", "Settings")) { openSettings() })
        if (pins.isNotEmpty()) out.add(DockView.Item(View(this).apply { setBackgroundColor(0x40FFFFFF) }, {}, null, true))
        for (p in pins) { val w = left.firstOrNull { owner[it.pid]?.exe == p.exe }; if (w != null) left.remove(w); out.add(DockView.Item(view(p.name, if (w == null) 0 else if (w.active && !w.small) 2 else 1) { spots[p.exe.path] = it; icon(p, it) }, { if (w != null) flip(w) else run(p, null, spots[p.exe.path]) }, { v -> if (w != null) windowMenu(v, w) else programMenu(v, p) })) }
        if (left.isNotEmpty()) out.add(DockView.Item(View(this).apply { setBackgroundColor(0x40FFFFFF) }, {}, null, true))
        for (w in left.take(6)) out.add(DockView.Item(view(w.title, if (w.active && !w.small) 2 else 1) { spots[keyOf(w)] = it; picture(w, it) }, { flip(w) }, { windowMenu(it, w) }))
        if (order.size > 1) out.add(own(Tile.Kind.WINDOWS, t("Mọi cửa sổ", "All windows")) { openWindows() })
        strip.show(out)
    }
    private fun windowMenu(at: View, w: Win) = menu(at, w.title, listOf(
        t("Nửa trái", "Left half") to { half(w, true) }, t("Nửa phải", "Right half") to { half(w, false) },
        (if (w.full) t("Thu về cỡ cũ", "Restore size") else t("Phóng to", "Maximize")) to { Engine.deskDo(w.h, FULL, 0, 0, 0, 0) },
        t("Đóng", "Close") to { Engine.deskDo(w.h, CLOSE, 0, 0, 0, 0) }), t("Buộc dừng", "Force stop") to { Engine.deskDo(w.h, KILL, 0, 0, 0, 0) })
    private fun half(w: Win, left: Boolean) { pinned = false; Engine.deskDo(w.h, PLACE, if (left) 0 else wide / 2, 0, if (left) wide / 2 else wide, high) }
    private fun menu(at: View, title: String?, rows: List<Pair<String, () -> Unit>>, danger: Pair<String, () -> Unit>? = null) {
        floating?.let { box.removeView(it) }
        val wideMenu = dp(224); val list = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(6), dp(6), dp(6), dp(6)); isClickable = true; Glass.on(this, scene, dp(18).toFloat(), 0x9E101722.toInt(), 0f, .9f, 24f) }
        val cover = FrameLayout(this).apply { elevation = dp(30).toFloat(); outlineProvider = null }
        fun close(after: () -> Unit = {}) { if (floating !== cover) return; floating = null; cover.isClickable = false; list.animate().alpha(0f).setDuration(120).withEndAction { box.removeView(cover) }; after() }
        cover.setOnClickListener { close() }; shut = { close() }
        if (title != null) list.addView(text(title, 12f, 0xB3FFFFFF.toInt(), true).apply { maxLines = 1; ellipsize = TextUtils.TruncateAt.END; setPadding(dp(12), dp(6), dp(12), dp(6)) })
        for ((k, row) in (rows + listOfNotNull(danger)).withIndex()) {
            if (danger != null && k == rows.size) list.addView(View(this).apply { setBackgroundColor(0x24FFFFFF) }, LinearLayout.LayoutParams(-1, 1).apply { setMargins(dp(10), dp(4), dp(10), dp(4)) })
            list.addView(text(row.first, 14.5f, if (danger != null && k == rows.size) Look.RED else Look.TEXT).apply { gravity = Gravity.CENTER_VERTICAL; maxLines = 1; ellipsize = TextUtils.TruncateAt.END; setPadding(dp(12), 0, dp(12), 0); background = Look.press(dp(12).toFloat()); setOnClickListener { close(row.second) } }, LinearLayout.LayoutParams(-1, dp(40)))
        }
        list.measure(View.MeasureSpec.makeMeasureSpec(wideMenu, View.MeasureSpec.EXACTLY), 0)
        val p = IntArray(2); val o = IntArray(2); at.getLocationInWindow(p); box.getLocationInWindow(o); val h = list.measuredHeight; val ax = p[0] - o[0]; val ay = p[1] - o[1]
        val up = ay - h - dp(8) > dp(6); val y = if (up) ay - h - dp(8) else minOf(ay + at.height + dp(4), box.height - h - dp(8)).coerceAtLeast(dp(6)); val x = (ax + at.width / 2 - wideMenu / 2).coerceIn(dp(12), maxOf(dp(12), box.width - wideMenu - dp(12)))
        cover.addView(list, FrameLayout.LayoutParams(wideMenu, -2).apply { leftMargin = x; topMargin = y }); box.addView(cover, FrameLayout.LayoutParams(-1, -1)); floating = cover; box.post(peek)
        list.pivotX = (ax + at.width / 2f - x).coerceIn(0f, wideMenu.toFloat()); list.pivotY = if (up) h.toFloat() else 0f; list.alpha = 0f; list.animate().alpha(1f).setDuration(110); Spring(list, .28f) { list.scaleX = .8f + .2f * it; list.scaleY = .8f + .2f * it }.apply { jump(0f); go(1f) }
    }
    private var shut: (() -> Unit)? = null

    // ---- mở chương trình ----
    private fun run(p: Program, forced: Boolean? = null, at: View? = null) {
        if (departure.leaving || dead || isFinishing) return
        if (!p.exe.canRead()) { toast(t("Không đọc được ${p.exe.name}", "Cannot read ${p.exe.name}")); return }
        val drive = try { GameDrive.read(filesDir, p.exe) }
            catch (e: Exception) { toast(e.userText()); return }
        if (drive.slot != 0 && forced == false) {
            toast(t("Game dùng PC riêng. Mở toàn màn hình hoặc chọn PC chung để mở cửa sổ.",
                "This game uses a private PC. Open full screen or choose Shared PC for windowed play."))
            return
        }
        val ticket = launch.begin() ?: return
        val mode = if (drive.slot != 0) true else forced
        fun recover() {
            if (!shown || dead || listening || departure.leaving) return
            listen()
            dockKey = ""
            fillDock()
            worker.execute { reload() }
        }
        if (mode != false) {
            remember()
            quiet()
        }
        fun abort() {
            if (!launch.pending(ticket)) return
            launch.clear(ticket)
            environment = null
            recover()
        }
        val ui = EnvironmentUi(this, { !dead && launch.pending(ticket) }, ::abort)
        environment = ui
        ui.open(p, drive) { ready ->
            ui.work({
                val prefs = Store.prefs(this)
                val key = "man." + p.exe.path
                mode ?: if (prefs.contains(key)) prefs.getBoolean(key, false) else p.library || usesGpu(p.exe)
            }) { full ->
                if (!shown || !launch.claim(ticket)) return@work
                launch.clear(ticket)
                environment = null
                if (packageName == "com.vigil.pc" && departure.resumeGameIfRunning()) {
                    recover()
                    return@work
                }
                if (full) {
                    if (!deskIdle()) {
                        recover()
                        departure.blocked()
                    } else { alone(ready, p.exe.path); recover() }
                } else {
                    recover()
                    window(ready, at ?: spots[p.exe.path])
                    closeSheet()
                }
                pinned = false
            }
        }
    }
    internal fun deskIdle() = launchingWindow == 0 && pendingWindow == null && !openingProgram &&
        !intent.hasExtra(RUN) && Engine.deskAlive() == 0
    private var pendingWindow: Pair<Program, View?>? = null
    private fun window(p: Program, at: View?) {
        if (!open) {
            pendingWindow = p to at
            screen.visibility = View.VISIBLE
            return
        }
        launchingWindow++
        val m = splash(p, at)
        box.postDelayed({ // tạo tiến trình mất vài mili giây: để khung hình đầu của hiệu ứng ra trước
            launchingWindow--
            if (dead || isFinishing) { m.drop(); return@postDelayed }
            val pid = Engine.deskRun(p.exe.path, p.args.toTypedArray(), (listOfNotNull(p.driverMask?.let { "--vg-profile=$it" }) + Store.flags(this)).joinToString(" "))
            if (pid <= 0) { m.close(); toast("${p.name}: " + EngineText.failure(pid)) }
            else {
                owner[pid] = p
                if (released) { m.drop(); return@postDelayed }
                Engine.deskDo(pid, HOLD, 0, 0, 0, 0)
                waits[pid] = m
                box.postDelayed({
                    if (waits.remove(pid, m)) {
                        Engine.deskDo(pid, FREE, 0, 0, 0, 0)
                        m.close()
                    }
                }, 8000)
            }
        }, 32)
    }
    private fun splash(p: Program, at: View?): Morph { // tấm kính mang biểu tượng, đứng đúng chỗ cửa sổ sắp hiện
        val r = places[p.exe.path] ?: android.graphics.RectF(box.width * .125f, box.height * .125f, box.width * .875f, box.height * .875f)
        val v = FrameLayout(this); val g = Glass.on(v, scene, dp(12).toFloat(), 0x8C101722.toInt(), 0f, .8f, 16f); val pic = pics.get(p.exe.path)
        v.addView(ImageView(this).apply { icon(p, this) }, FrameLayout.LayoutParams(dp(64), dp(64), Gravity.CENTER))
        box.addView(v, box.indexOfChild(dock), FrameLayout.LayoutParams(r.width().roundToInt(), r.height().roundToInt()).apply { leftMargin = r.left.roundToInt(); topMargin = r.top.roundToInt(); rightMargin = -box.width; bottomMargin = -box.height })
        return Morph(box, v, r, dp(12).toFloat(), g, pic, { spots[p.exe.path]?.takeIf { at == null || !at.isAttachedToWindow || !at.isShown } ?: at }).apply { open() }
    }
    private fun alone(p: Program, original: String) {
        try {
            val intent = Launch.intent(this, p.exe, p.args, p.driverMask, driveSlot = p.driveSlot)
            if (PerformanceReports.enabled(this)) intent.putExtra(PerformanceReports.TITLE, p.name)
            remember()
            place.selected = original
            if (departure.launch(intent)) return
            departure.blocked()
        } catch (e: Exception) { toast(e.userText()) }
    }

    // ---- các tấm nổi ----
    private fun openSheet(name: String, w: Int, h: Int, fill: (LinearLayout) -> Unit) { // "start" phủ kín màn hình, còn lại là cửa sổ kính; tất cả bung ra từ biểu tượng trên Dock
        closeSheet(); val whole = name == "start"
        leavingPlates.remove(name)?.let { (m, v, back) -> if ((whole || name == "settings") && !m.gone) { m.reopen(); plate = m; sheet = v; sheetName = name; sheetBack = back; (v.tag as? Runnable)?.run(); v.isEnabled = true; settle(); return }; m.drop() }
        val s = View(this).apply { setBackgroundColor(if (whole) 0 else 0x33000000); alpha = 0f; setOnClickListener { closeSheet() } }
        lateinit var g: Glass
        val v = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; isClickable = true; if (whole) { g = Glass.on(this, scene, 0f, 0x4D0A1020, 0f, 0f, 0f); setOnClickListener { closeSheet() } } else g = Glass.on(this, scene, dp(26).toFloat(), 0x99101722.toInt(), 0f, 1f, 18f) }
        sheetName = name; sheetBack = null; fill(v)
        val ph = if (whole) box.height else minOf(h, box.height - dp(28)); val pw = if (whole) box.width else minOf(w, box.width - dp(48)); val l = (box.width - pw) / 2; val t = (box.height - ph) / 2
        val at = box.indexOfChild(dock); box.addView(s, at, FrameLayout.LayoutParams(-1, -1)); box.addView(v, at + 1, FrameLayout.LayoutParams(pw, ph).apply { leftMargin = l; topMargin = t })
        val key = "own:" + when (name) { "library" -> Tile.Kind.SHOP; "start" -> Tile.Kind.APPS; "files" -> Tile.Kind.FILES; "settings" -> Tile.Kind.GEAR; else -> Tile.Kind.WINDOWS }
        val m = Morph(box, v, android.graphics.RectF(l.toFloat(), t.toFloat(), (l + pw).toFloat(), (t + ph).toFloat()), if (whole) 0f else dp(26).toFloat(), g, pics.get(key), { spots[key] }) { k -> s.alpha = k.coerceIn(0f, 1f); s.isClickable = plate?.v === v; val z = 1 - .07f * k.coerceIn(0f, 1f); for (d in arrayOf(icons, widgets)) { d.scaleX = z; d.scaleY = z }; if (k <= 0f) box.post { if (plate?.v !== v) box.removeView(s) } }
        plate = m
        sheet = v
        if (place.page == name) m.settled() else m.open()
        settle(); box.post(peek)
    }
    private fun closeSheet() {
        val v = sheet ?: return; val m = plate ?: return
        pageList = null
        fileDir = null
        search = null
        place.page = ""
        place.detail = ""
        place.mark = null
        val name = sheetName; val back = sheetBack; sheet = null; plate = null
        getSystemService(InputMethodManager::class.java).hideSoftInputFromWindow(box.windowToken, 0)
        leavingPlates[name] = Triple(m, v, back); m.close { if (leavingPlates[name]?.first === m) leavingPlates.remove(name) }
        settle()
    }
    private inner class Tiles(val list: List<Program>, val size: Int) : BaseAdapter() {
        override fun getCount() = list.size; override fun getItem(i: Int) = list[i]; override fun getItemId(i: Int) = i.toLong()
        override fun getView(i: Int, old: View?, parent: ViewGroup?): View {
            val v = old as? LinearLayout ?: LinearLayout(this@DesktopActivity).apply {
                orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER_HORIZONTAL; setPadding(dp(4), dp(8), dp(4), dp(6)); background = Look.press(dp(14).toFloat())
                addView(ImageView(context), LinearLayout.LayoutParams(size, size))
                addView(shade(text("", 12.5f, -1, true)).apply { gravity = Gravity.CENTER_HORIZONTAL; maxLines = 2; ellipsize = TextUtils.TruncateAt.END; setPadding(0, dp(6), 0, 0) }, LinearLayout.LayoutParams(-1, -2))
            }
            val p = list[i]; v.markPlayed(p.exe.path == place.selected); icon(p, v.getChildAt(0) as ImageView); (v.getChildAt(1) as TextView).text = p.name
            v.setOnClickListener { run(p, null, v.getChildAt(0)) }; v.setOnLongClickListener { programMenu(v, p); true }
            return v
        }
    }
    private fun programMenu(at: View, p: Program) {
        val key = "man." + p.exe.path
        fun keep(full: Boolean) { Store.prefs(this).edit().putBoolean(key, full).apply(); run(p, full) }
        menu(at, p.name, listOf(
            t("Mở trong cửa sổ", "Open in a window") to { keep(false) },
            t("Mở toàn màn hình", "Open full screen") to { keep(true) },
            t("Cấu hình game", "Game settings") to { openRuntime(p) },
            t("Quản lý game", "Manage game") to { library.manage(p) },
            t("Tới thư mục", "Show folder") to { openFiles(p.exe.parentFile ?: Store.root(this)) }
        ))
    }
    private fun driveSettings(list: LinearLayout, exe: File) {
        var drive = try { GameDrive.read(filesDir, exe) } catch (e: Exception) { toast(e.userText()); null }
        val options = GameDrive.SLOTS.map { GameDrive(it).title() }.toTypedArray()
        fun caption() = t("Môi trường", "Environment") + "  ·  " + (drive?.title() ?: t("Chọn lại", "Choose again")) + "  ›"
        val info = text(t(
            "PC riêng chạy toàn màn hình và có ổ C, registry, save và gói cài đặt riêng. Chọn cùng PC cho bộ cài và game. Đổi PC giữ nguyên dữ liệu cũ. Thư mục game vẫn dùng chung.",
            "Private PCs run full screen with their own C drive, registry, saves and installed packages. Choose the same PC for setup and play. Switching keeps the old files. The game folder stays shared."),
            13f, Look.DIM).apply { setPadding(dp(4), dp(8), dp(4), dp(12)) }
        lateinit var picker: TextView
        picker = action(caption()) {
            GlassDialog(this).setTitle(t("Môi trường của game", "Game environment"))
                .setSingleChoiceItems(options, drive?.slot ?: -1) { dialog, index ->
                    dialog.dismiss()
                    try {
                        val selected = GameDrive(index)
                        selected.save(filesDir, exe)
                        drive = selected
                        picker.text = caption()
                    } catch (e: Exception) { toast(e.userText()) }
                }.show()
        }
        list.addView(picker, LinearLayout.LayoutParams(-1, dp(48)))
        list.addView(info)
        list.addView(action(t("Mở ổ C đã chọn", "Open selected C drive")) {
            val selected = drive ?: return@action
            try { openFiles(selected.root(filesDir)) } catch (e: Exception) { toast(e.userText()) }
        })
    }

    private fun openRuntime(p: Program) = openSheet("runtime", dp(540), dp(406)) { v ->
        head(v, p.name, null)
        val list = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16), 0, dp(16), dp(16))
        }
        if (p.exe.extension.equals("exe", true)) driveSettings(list, p.exe)
        RuntimeSettings(list, p.exe).show()
        v.addView(ScrollView(this).apply { addView(list) }, LinearLayout.LayoutParams(-1, 0, 1f))
    }
    private fun action(label: String, click: () -> Unit) = text(label, 14f, Look.INK, true).apply {
        gravity = Gravity.CENTER
        setPadding(dp(16), dp(10), dp(16), dp(10))
        background = Look.press(dp(12).toFloat(), Look.round(Look.TEAL, dp(12).toFloat()))
        setOnClickListener { click() }
    }

    private fun openLibrary(): Unit = openSheet("library", dp(710), dp(420)) { v ->
        head(v, t("Kho game", "Game library"), null)
        val tools = LinearLayout(this).apply {
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(18), 0, dp(18), dp(8))
            addView(action(t("+ Thêm game", "+ Add game")) { library.add() })
        }
        tools.addView(text(t("Chạm để chơi · Giữ để quản lý", "Tap to play · Hold to manage"), 12f, Look.DIM)
            .apply { setPadding(dp(14), 0, 0, 0) })
        v.addView(tools)
        val grid = GridView(this).apply {
            numColumns = GridView.AUTO_FIT
            columnWidth = dp(112)
            selector = ColorDrawable(0)
            setPadding(dp(10),0,dp(10),dp(10))
        }
        val empty = LinearLayout(this).apply {
            gravity = Gravity.CENTER
            orientation = LinearLayout.VERTICAL
            addView(action(t("+ Thêm game", "+ Add game")) { library.add() })
            addView(text(t("Chọn thư mục hoặc EXE từ điện thoại hay ổ OTG.", "Select a folder or EXE from your phone or OTG drive."), 14f, Look.DIM)
                .apply { gravity = Gravity.CENTER; setPadding(dp(18), dp(12), dp(18), 0) })
        }
        v.addView(FrameLayout(this).apply { addView(grid); addView(empty) }, LinearLayout.LayoutParams(-1,0,1f))
        grid.emptyView = empty
        pageList = grid
        v.tag = Runnable {
            tools.visibility = if (programs.isEmpty()) View.GONE else View.VISIBLE
            grid.adapter = Tiles(programs, dp(64))
            restoreList(grid, programs.map { it.exe.path })
        }.also { it.run() }
    }

    private fun openStart(): Unit = openSheet("start", 0, 0) { v ->
        val grid = GridView(this).apply { numColumns = GridView.AUTO_FIT; columnWidth = dp(108); stretchMode = GridView.STRETCH_SPACING_UNIFORM; selector = ColorDrawable(0); verticalSpacing = dp(6); isVerticalScrollBarEnabled = false; clipToPadding = false; setPadding(dp(90), dp(8), dp(90), dp(90)) }
        val none = text("", 14f, Look.DIM).apply { gravity = Gravity.CENTER; setPadding(dp(40), 0, dp(40), 0); setLineSpacing(0f, 1.25f) }
        val find = EditText(this).apply { hint = t("Tìm chương trình", "Search programs"); setHintTextColor(Look.DIM); setTextColor(Look.TEXT); textSize = 15f; gravity = Gravity.CENTER; background = Look.round(0x2EFFFFFF, dp(19).toFloat(), 0x38FFFFFF, 1); setPadding(dp(18), 0, dp(18), 0); setSingleLine(); inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS; imeOptions = android.view.inputmethod.EditorInfo.IME_FLAG_NO_FULLSCREEN or android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI }
        pageList = grid
        search = find
        if (place.page == "start") find.setText(place.detail)
        val fill = Runnable {
            pageList = grid
            search = find
            val q = find.text.toString().trim(); val some = programs.filter { it.name.contains(q, true) }
            grid.adapter = Tiles(some, dp(64))
            restoreList(grid, some.map { it.exe.path }); grid.visibility = if (some.isEmpty()) View.GONE else View.VISIBLE; none.visibility = if (some.isEmpty()) View.VISIBLE else View.GONE
            none.text = if (q.isNotEmpty()) t("Không có chương trình nào tên “$q”", "No program named “$q”") else if (host != null) t("Chưa có chương trình nào. Mở Kho game để thêm, hoặc mở Tệp và chạm vào một tệp EXE.", "No programs yet. Add one in Game library, or open Files and tap an EXE.") else t("Chưa có chương trình nào. Mở Tệp, tới thư mục có tệp EXE và chạm vào nó.", "No programs yet. Open Files, go to a folder with an EXE and tap it.")
        }
        v.tag = fill
        find.addTextChangedListener(object : TextWatcher { override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}; override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}; override fun afterTextChanged(s: Editable?) = fill.run() })
        v.addView(find, LinearLayout.LayoutParams(dp(280), dp(38)).apply { gravity = Gravity.CENTER_HORIZONTAL; setMargins(0, dp(18), 0, dp(10)) })
        v.addView(FrameLayout(this).apply { addView(grid, FrameLayout.LayoutParams(-1, -1)); addView(none, FrameLayout.LayoutParams(-1, -1)) }, LinearLayout.LayoutParams(-1, 0, 1f))
        fill.run()
    }
    private var asked = 0L
    private fun shutDown() {
        if (wins.isNotEmpty() && System.currentTimeMillis() - asked > 4000) { asked = System.currentTimeMillis(); toast(t("${wins.size} cửa sổ đang mở. Bấm Tắt máy lần nữa để đóng hết", "${wins.size} windows are open. Tap Shut down again to close them")); return }
        val v = View(this).apply { setBackgroundColor(Color.BLACK); alpha = 0f; isClickable = true }; box.addView(v, FrameLayout.LayoutParams(-1, -1)); v.elevation = dp(40).toFloat()
        v.animate().alpha(1f).setDuration(220).withEndAction { finishAndRemoveTask() }
    }
    // ---- màn hình của app chứa engine (kho game, cài đặt), mở thành cửa sổ nổi trên màn hình này ----
    private val host by lazy { @Suppress("DEPRECATION") packageManager.queryIntentActivities(Intent("com.vigil.engine.HOST").setPackage(packageName), 0).firstOrNull()?.activityInfo?.let { android.content.ComponentName(it.packageName, it.name) } }
    private fun openHost(screen: String) {
        closeSheet(); val to = host ?: return
        try { startActivity(Intent().setComponent(to).putExtra("screen", screen).addFlags(Intent.FLAG_ACTIVITY_NO_ANIMATION or Intent.FLAG_ACTIVITY_SINGLE_TOP)) } catch (e: RuntimeException) { android.util.Log.w("Vigil", "host", e) }
    }
    private fun openWindows(): Unit = openSheet("windows", box.width - dp(48), dp(270)) { v ->
        v.addView(text(t("Cửa sổ đang mở", "Open windows"), 15f, Look.TEXT, true).apply { setPadding(dp(20), dp(14), dp(20), dp(2)) })
        val row = LinearLayout(this).apply { setPadding(dp(12), dp(6), dp(12), dp(12)); clipChildren = false; clipToPadding = false }
        for (w in wins) {
            val tw = dp(230); val th = dp(140); val aw = maxOf(1, w.r - w.l); val ah = maxOf(1, w.b - w.t); val k = minOf(tw.toFloat() / aw, th.toFloat() / ah); val pw = maxOf(1, (aw * k).toInt()); val ph = maxOf(1, (ah * k).toInt())
            val pic = ImageView(this).apply { scaleType = ImageView.ScaleType.FIT_CENTER; background = Look.round(0x33000000, dp(14).toFloat()); clipToOutline = true }
            val job = worker.job
            worker.execute { val px = IntArray(pw * ph); if (Engine.deskThumb(w.h, px, pw, ph)) { val b = Bitmap.createBitmap(px, pw, ph, Bitmap.Config.RGB_565); runOnUiThread { if (!dead && !released && worker.active && worker.job === job) pic.setImageBitmap(b) } } }
            val card = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; contentDescription = w.title; addView(pic, LinearLayout.LayoutParams(tw, th)); addView(LinearLayout(context).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(dp(2), dp(8), 0, 0); addView(ImageView(context).also { picture(w, it) }, LinearLayout.LayoutParams(dp(20), dp(20))); addView(text(w.title, 13f).apply { maxLines = 1; ellipsize = TextUtils.TruncateAt.END; setPadding(dp(8), 0, dp(8), 0) }, LinearLayout.LayoutParams(tw - dp(24), -2)) }) }
            card.setOnTouchListener(object : View.OnTouchListener { // vuốt lên để đóng, bám ngón tay
                var x0 = 0f; var y0 = 0f; var pull = false; val slop = ViewConfiguration.get(this@DesktopActivity).scaledTouchSlop; var speed: VelocityTracker? = null
                override fun onTouch(c: View, e: MotionEvent): Boolean {
                    val up = y0 - e.rawY
                    when (e.actionMasked) {
                        MotionEvent.ACTION_DOWN -> { x0 = e.rawX; y0 = e.rawY; pull = false; speed = VelocityTracker.obtain(); c.animate().cancel() }
                        MotionEvent.ACTION_MOVE -> { if (!pull && up > slop && up > abs(e.rawX - x0)) { pull = true; c.parent.requestDisallowInterceptTouchEvent(true) }; if (pull) { c.translationY = if (up > 0) -up else -up * .2f; c.alpha = (1 - up / dp(220)).coerceIn(.2f, 1f) } }
                        MotionEvent.ACTION_UP -> { speed?.computeCurrentVelocity(1000); val v0 = -(speed?.yVelocity ?: 0f); speed?.recycle(); speed = null
                            if (!pull) { closeSheet(); raise(w) } else if (up > dp(80) || v0 > dp(500)) { Engine.deskDo(w.h, CLOSE, 0, 0, 0, 0); c.animate().translationY(-dp(260).toFloat()).alpha(0f).setDuration(180).setInterpolator(Look.OUT).withEndAction { row.removeView(c); if (row.childCount == 0) closeSheet() } } else c.animate().translationY(0f).alpha(1f).setDuration(220).setInterpolator(Look.OUT) }
                        MotionEvent.ACTION_CANCEL -> { speed?.recycle(); speed = null; c.animate().translationY(0f).alpha(1f).setDuration(220).setInterpolator(Look.OUT) }
                    }
                    speed?.addMovement(e)
                    return true
                }
            })
            row.addView(card, LinearLayout.LayoutParams(tw, -2).apply { setMargins(dp(8), dp(4), dp(8), 0) })
        }
        v.addView(HorizontalScrollView(this).apply { isHorizontalScrollBarEnabled = false; clipToPadding = false; addView(row) }, LinearLayout.LayoutParams(-1, 0, 1f))
        v.addView(text(t("Chạm để chuyển, vuốt lên để đóng", "Tap to switch, swipe up to close"), 12f, Look.DIM).apply { setPadding(dp(20), 0, dp(20), dp(14)) })
    }
    private fun openSettings(): Unit = openSheet("settings", dp(700), dp(400)) { fillSettings(it) }
    private fun fillSettings(v: LinearLayout, initial: Int = 1) {
        v.removeAllViews()
        head(v, t("Cài đặt", "Settings"), null)
        val list = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(14), 0, dp(20), dp(16)) }
        val scroll = ScrollView(this).apply { addView(list) }; val side = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(10), dp(2), dp(6), dp(10)) }
        fun line(a: String, b: String, right: View) = list.addView(LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(0, dp(10), 0, dp(10)); addView(LinearLayout(context).apply { orientation = LinearLayout.VERTICAL; addView(text(a, 15f)); if (b.isNotEmpty()) addView(text(b, 12.5f, Look.DIM).apply { setPadding(0, dp(2), dp(12), 0); setLineSpacing(0f, 1.15f) }) }, LinearLayout.LayoutParams(0, -2, 1f)); addView(right) })
        lateinit var panel: EnginePanel
        fun general() {
        panel.language {
            val index = box.indexOfChild(bar)
            box.removeView(bar)
            makeBar()
            box.removeView(bar)
            box.addView(bar, index)
            front.text = wins.firstOrNull { it.active && !it.small }?.title ?: "Vigil"
            tick()
            dockKey = ""
            fillDock()
            fillSettings(v, 0)
            if (open) try { startForegroundService(Intent(this, DeskKeep::class.java)) } catch (_: IllegalStateException) { }
        }
        val sizes = LinearLayout(this).apply { background = Look.round(0x14FFFFFF, dp(12).toFloat()); setPadding(dp(3), dp(3), dp(3), dp(3)) }
        val was = desktopPreset(this)
        fun pick(now: Int) { sizes.removeAllViews(); listOf(t("Lớn", "Large"), t("Vừa", "Medium"), t("Nhỏ", "Small")).forEachIndexed { i, s -> sizes.addView(text(s, 13.5f, if (i == now) Look.INK else Look.TEXT).apply { gravity = Gravity.CENTER; minHeight = dp(38); background = Look.press(dp(9).toFloat(), if (i == now) Look.round(Look.TEAL, dp(9).toFloat()) else null); setOnClickListener { Store.prefs(context).edit().putInt("ban.co", i).apply(); pick(i); if (i != was) toast(t("Cỡ mới có tác dụng ở lần mở máy sau", "The new size applies next time you start")) } }, LinearLayout.LayoutParams(dp(64), -2)) } }
        val prefs = Store.prefs(this)
        line(t("Tải ảnh bìa qua mạng", "Download covers online"),
            t("Chỉ gửi tên game đã lọc đến Steam.", "Only the cleaned title is sent to Steam."), Switch(this).apply {
                isChecked = prefs.getBoolean("covers.online", false)
                setOnCheckedChangeListener { _, on -> prefs.edit().putBoolean("covers.online", on).apply() }
            })
        if (PerformanceReports.available(this)) {
            val title = t("Chia sẻ chẩn đoán", "Share diagnostics")
            line(title, t("Gửi tên game, mẫu máy, chip, FPS, nhiệt và lỗi đến Firebase sau phiên toàn màn hình. Không gửi đường dẫn hay log thô.",
                "Send game title, device model, chip, FPS, temperature and errors to Firebase after full-screen sessions. No paths or raw logs."),
                Switch(this).apply {
                    contentDescription = title
                    isChecked = PerformanceReports.enabled(this@DesktopActivity)
                    setOnClickListener {
                        if (!PerformanceReports.change(this@DesktopActivity, isChecked)) {
                            isChecked = PerformanceReports.enabled(this@DesktopActivity)
                            toast(t("Không thể đổi chẩn đoán", "Could not change diagnostic sharing"))
                        }
                    }
                })
        }
        pick(was); line(t("Cỡ chữ và cửa sổ", "Text and window size"), "", sizes)
        val m = ActivityManager.MemoryInfo().also { getSystemService(ActivityManager::class.java).getMemoryInfo(it) }
        line(t("Bộ nhớ", "Memory"), t("Còn trống %.1f GB trên %.1f GB", "%.1f GB free of %.1f GB").format(m.availMem / 1073741824f, m.totalMem / 1073741824f), android.widget.Space(this))
        if (host != null) line(t("Game và engine", "Games and engine"), t("Kho game, engine cho từng game, đồ hoạ, bộ nhớ.", "Library, engine per game, graphics, memory."), text(t("Mở", "Open"), 13.5f, Look.TEXT, true).apply { gravity = Gravity.CENTER; setPadding(dp(18), dp(9), dp(18), dp(9)); background = Look.press(dp(12).toFloat(), Look.round(0x24FFFFFF, dp(12).toFloat())); setOnClickListener { openHost("settings") } })
        val d = android.os.StatFs(filesDir.path); line(t("Ổ C:", "Drive C:"), t("Còn trống %.0f GB", "%.0f GB free").format(d.availableBytes / 1073741824f), android.widget.Space(this))
        otg(::line)
        line(t("Máy này", "This PC"), "${Build.MODEL}, Android ${Build.VERSION.RELEASE}, Vigil Engine, $wide × $high", android.widget.Space(this))
        }
        var at = 0; lateinit var go: (Int) -> Unit
        panel = EnginePanel(this, list) { val y = scroll.scrollY; go(at); scroll.post { scroll.scrollTo(0, y) } }
        fun storage() {
            line(t("Xuất save", "Export saves"), t("Lưu một thư mục thành .vsave", "Save a folder as .vsave"),
                action(t("Xuất", "Export")) { library.storage(false) })
            line(t("Nhập save", "Import saves"), t("Giữ bản cũ cạnh thư mục đích", "Keep previous files beside the destination"),
                action(t("Nhập", "Import")) { library.storage(true) })
            line(t("Bản cũ", "Previous saves"), "*.bak-*", action(t("Mở", "Open")) {
                val choices = GameDrive.SLOTS.map { GameDrive(it) }
                GlassDialog(this).setTitle(t("Chọn PC", "Choose PC")).setItems(
                    choices.map { it.title() }.toTypedArray()) { _, index ->
                    try {
                        val home = choices[index].userFolder(filesDir, "Documents").parentFile!!
                        if (home.isDirectory) openFiles(home) else toast(t("PC chưa có dữ liệu", "This PC has no data yet"))
                    } catch (e: Exception) { toast(e.userText()) }
                }.show()
            })
        }
        val pages = listOf(t("Chung", "General")) + EnginePanel.Page.entries.map {
            if (it == EnginePanel.Page.COMPAT) "Windows Runtime" else t(it.vi, it.en)
        } + t("Lưu trữ", "Storage")
        go = { i -> if (i != at) scroll.scrollTo(0, 0); at = i; list.removeAllViews()
            when (i) {
                0 -> general()
                pages.lastIndex -> storage()
                EnginePanel.Page.COMPAT.ordinal + 1 -> RuntimeSettings(list, null).show()
                else -> panel.show(EnginePanel.Page.entries[i - 1])
            }
            for (n in 0 until side.childCount) side.getChildAt(n).let { it.isSelected = n == i; it.background = Look.press(dp(10).toFloat(), if (n == i) Look.round(0x2EFFFFFF, dp(10).toFloat()) else null) } }
        pages.forEachIndexed { i, n -> side.addView(text(n, 14f).apply { gravity = Gravity.CENTER_VERTICAL; minHeight = dp(44); setPadding(dp(8), dp(4), dp(4), dp(4)); setOnClickListener { go(i) } }, LinearLayout.LayoutParams(-1, -2)) }
        v.addView(LinearLayout(this).apply { addView(ScrollView(context).apply { isVerticalScrollBarEnabled = false; addView(side) }, LinearLayout.LayoutParams(dp(150), -1)); addView(scroll, LinearLayout.LayoutParams(0, -1, 1f)) }, LinearLayout.LayoutParams(-1, 0, 1f))
        go(initial)
    }
    /** Ổ và thiết bị cắm qua OTG, kèm chương trình đang dùng ổ. */
    private fun otg(line: (String, String, View) -> Unit) {
        val gb = { n: Long -> "%.0f".format(n / 1073741824f) }
        val found = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.END }
        line(t("Thiết bị OTG", "OTG devices"), t("Ổ rời, tay cầm, chuột, bàn phím đang cắm vào máy.", "Drives, gamepads, mice and keyboards plugged into this device."), found)
        fun read() { val job = worker.job; worker.execute {
            val disks = Otg.disks(this); val more = Otg.gadgets(this)
            runOnUiThread {
                if (dead || !worker.active || job !== worker.job) return@runOnUiThread
                found.removeAllViews()
                fun row(a: String, b: String, live: Boolean) { found.addView(text(a, 14f, Look.TEXT, true).apply { gravity = Gravity.END; maxLines = 1; ellipsize = TextUtils.TruncateAt.END; maxWidth = dp(260); setPadding(0, dp(4), 0, 0) }); if (b.isNotEmpty()) found.addView(text(b, 12.5f, if (live) Look.TEAL else Look.DIM).apply { gravity = Gravity.END; maxWidth = dp(260) }) }
                for (d in disks) {
                    val size = if (d.dir == null) t("Đang cắm, chưa đọc được", "Plugged in, not readable yet") else t("Còn trống ${gb(d.free)} / ${gb(d.total)} GB", "${gb(d.free)} of ${gb(d.total)} GB free")
                    row(d.name, size + if (d.by.isNotEmpty()) t(". Đang mở: ", ". In use: ") + d.by.joinToString() else if (d.dir != null) t(". Chưa dùng", ". Not in use") else "", d.by.isNotEmpty())
                }
                for (n in more) row(n, t("Đang cắm", "Plugged in"), false)
                if (disks.isEmpty() && more.isEmpty()) found.addView(text(t("Chưa cắm gì", "Nothing plugged in"), 13.5f, Look.DIM))
            } } }
        plugged = { if (found.isAttachedToWindow) read() }
        read()
    }
    private fun head(v: LinearLayout, title: String, back: (() -> Unit)?): TextView { // nút đỏ đóng ở góc trái như macOS
        val label = text(title, 15f, Look.TEXT, true).apply { maxLines = 1; ellipsize = TextUtils.TruncateAt.START; gravity = Gravity.CENTER }
        v.addView(FrameLayout(this).apply {
            addView(label, FrameLayout.LayoutParams(-1, -1).apply { leftMargin = dp(100); rightMargin = dp(100) })
            addView(LinearLayout(context).apply { gravity = Gravity.CENTER_VERTICAL; addView(CloseDot(context, t("Đóng", "Close")).apply { setOnClickListener { closeSheet() } }, LinearLayout.LayoutParams(dp(46), -1)); if (back != null) addView(Glyph(context, Glyph.Kind.BACK, t("Quay lại", "Back")).apply { setOnClickListener { back() } }, LinearLayout.LayoutParams(dp(40), -1)) }, FrameLayout.LayoutParams(-2, -1))
        }, LinearLayout.LayoutParams(-1, dp(44)))
        return label
    }

    // ---- Tệp ----
    private fun openFiles(from: File): Unit = openSheet("files", dp(720), dp(400)) { v ->
        var here = from; var held: Pair<File, Boolean>? = null; lateinit var go: (File) -> Unit
        val places = listOf(t("Ổ C:", "Drive C:") to Store.root(this), t("Game", "Games") to Store.games(this),
            t("Đã chép", "Imported") to Store.imports(this), t("Sao lưu", "Backups") to File(filesDir, "backups").apply { mkdirs() },
            t("Từ máy tính", "From computer") to Store.outside(this),
            t("Điện thoại", "Phone") to android.os.Environment.getExternalStorageDirectory()) + Otg.places(this) + Store.folders(this).map { it.name to it }
        val label = head(v, "", null)
        val list = ListView(this).apply { divider = null; isVerticalScrollBarEnabled = false; selector = ColorDrawable(0); setPadding(dp(4), 0, dp(10), dp(10)); clipToPadding = false }
        pageList = list
        val none = text("", 14f, Look.DIM).apply { gravity = Gravity.CENTER; setPadding(dp(30), 0, dp(30), 0) }
        val side = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(6), dp(6), dp(6), dp(6)) }
        val paste = text(t("Dán vào đây", "Paste here"), 14f, Look.INK, true).apply { gravity = Gravity.CENTER; background = Look.press(dp(12).toFloat(), Look.round(Look.TEAL, dp(12).toFloat())); visibility = View.GONE }
        val name = { f: File -> places.filter { f.path == it.second.path || f.path.startsWith(it.second.path + "/") }.maxByOrNull { it.second.path.length }?.let { it.first + f.path.removePrefix(it.second.path).replace("/", " › ") } ?: f.path }
        fun work(say: String, act: () -> Boolean) {
            // Không ngắt giữa chừng khi người dùng đang chép hoặc di chuyển tệp.
            GameDeparture.fileWrites++
            thread(name = "vigil-files") {
                val ok = runCatching(act).getOrDefault(false)
                runOnUiThread {
                    GameDeparture.fileWrites--
                    if (!dead && shown && worker.active) {
                        if (!ok) toast(say)
                        go(here)
                    }
                }
            }
        }
        fun asked(title: String, was: String, act: (String) -> Unit) {
            val e = EditText(this).apply { setText(was); setSingleLine(); setSelection(was.length); imeOptions = android.view.inputmethod.EditorInfo.IME_FLAG_NO_FULLSCREEN or android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI }
            GlassDialog(this).setTitle(title).setView(FrameLayout(this).apply { setPadding(dp(20), dp(4), dp(20), 0); addView(e) }).setPositiveButton(t("Xong", "Done")) { _, _ -> val s = e.text.toString().trim(); if (s.isEmpty() || s == "." || s == ".." || s.any { it in "\\/:*?\"<>|" }) toast(t("Tên không dùng được: \\ / : * ? \" < > |", "A name can't contain \\ / : * ? \" < > |")) else act(s) }.setNegativeButton(t("Thôi", "Cancel"), null).show()
        }
        fun free(dir: File, n: String): File { var f = File(dir, n); var i = 2; while (f.exists()) { val dot = n.lastIndexOf('.').takeIf { it > 0 } ?: n.length; f = File(dir, n.substring(0, dot) + " ($i)" + n.substring(dot)); i++ }; return f }
        paste.setOnClickListener { val (src, move) = held ?: return@setOnClickListener; held = null; paste.visibility = View.GONE; val to = here
            if (to.path == src.path || to.path.startsWith(src.path + "/")) { toast(t("Không thể đặt thư mục vào trong chính nó", "A folder can't go inside itself")); return@setOnClickListener }
            if (move && to.path == src.parent) return@setOnClickListener
            toast(t("Đang chép ${src.name}", "Copying ${src.name}")); work(t("Không chép được ${src.name}", "Could not copy ${src.name}")) { val d = free(to, src.name); if (move && src.renameTo(d)) true else { val ok = src.copyRecursively(d, false); if (ok && move) src.deleteRecursively() else ok } } }
        val rows = object : BaseAdapter() {
            var files = listOf<File>()
            override fun getCount() = files.size; override fun getItem(i: Int) = files[i]; override fun getItemId(i: Int) = i.toLong()
            override fun getView(i: Int, old: View?, parent: ViewGroup?): View {
                val f = files[i]; val dir = f.isDirectory; val exe = f.extension.lowercase() in setOf("exe", "jar")
                val r = LinearLayout(this@DesktopActivity).apply { gravity = Gravity.CENTER_VERTICAL; background = Look.press(dp(12).toFloat()); setPadding(dp(8), 0, dp(12), 0); minimumHeight = dp(50) }
                r.addView(if (exe) ImageView(r.context).also { icon(Program(f.name, f), it) } else Glyph(r.context, if (dir) Glyph.Kind.FOLDER else Glyph.Kind.FILE, "").apply { isClickable = false; background = null; tint = if (dir) 0xFF7CC8FF.toInt() else 0xCCFFFFFF.toInt() }, LinearLayout.LayoutParams(dp(30), dp(30)))
                r.addView(text(f.name, 14.5f).apply { maxLines = 1; ellipsize = TextUtils.TruncateAt.MIDDLE; setPadding(dp(12), 0, dp(12), 0) }, LinearLayout.LayoutParams(0, -2, 1f))
                if (!dir) r.addView(text(android.text.format.Formatter.formatShortFileSize(r.context, f.length()), 12.5f, Look.DIM).apply { fontFeatureSettings = "tnum" })
                r.markPlayed(f.path == place.selected)
                r.setOnClickListener { if (dir) go(f) else if (exe) run(Program(Programs.tidy(f.nameWithoutExtension), f)) else outside(f) }
                r.setOnLongClickListener {
                    menu(r, f.name, listOfNotNull(if (dir || f.extension.equals("exe", true)) t("Thêm vào kho", "Add to library") to { library.select(f) } else null, if (exe) t("Mở trong cửa sổ", "Open in a window") to { run(Program(Programs.tidy(f.nameWithoutExtension), f), false) } else null, if (exe) t("Mở toàn màn hình", "Open full screen") to { run(Program(Programs.tidy(f.nameWithoutExtension), f), true) } else null,
                        t("Chép", "Copy") to { held = f to false; paste.visibility = View.VISIBLE }, t("Cắt", "Cut") to { held = f to true; paste.visibility = View.VISIBLE }, t("Đổi tên", "Rename") to { asked(t("Đổi tên", "Rename"), f.name) { n -> work(t("Không đổi tên được", "Could not rename")) { File(f.parentFile, n).let { !it.exists() && f.renameTo(it) } } } }),
                        t("Xoá", "Delete") to { GlassDialog(this@DesktopActivity).setTitle(t("Xoá ${f.name}?", "Delete ${f.name}?")).setMessage(t("Không lấy lại được.", "This can't be undone.")).setPositiveButton(t("Xoá", "Delete")) { _, _ -> work(t("Không xoá được hết ${f.name}", "Could not delete all of ${f.name}")) { f.deleteRecursively() } }.setNegativeButton(t("Giữ lại", "Keep"), null).show() })
                    true
                }
                return r
            }
        }
        go = goHere@ { d ->
            if (pageList !== list) return@goHere
            fileDir = d
            here = d; label.text = name(d)
            for (i in 0 until side.childCount) (side.getChildAt(i) as? TextView)?.let { x -> (x.tag as? File)?.let { x.background = Look.press(dp(12).toFloat(), if (it.path == d.path) Look.round(0x2EFFFFFF, dp(12).toFloat()) else null) } }
            val job = worker.job
            worker.execute {
                val all = d.listFiles(); val sorted = all?.filter { !it.name.startsWith(".") }?.sortedWith(compareBy({ !it.isDirectory }, { it.name.lowercase() })) ?: emptyList()
                runOnUiThread { if (here == d && pageList === list && worker.active && worker.job === job) { rows.files = sorted; rows.notifyDataSetChanged(); restoreList(list, sorted.map { it.path }); none.visibility = if (sorted.isEmpty()) View.VISIBLE else View.GONE; none.text = if (all == null) t("Chưa có quyền đọc thư mục này. Cấp quyền truy cập mọi tệp cho app.", "This folder can't be read. Allow the app to access all files.") else t("Thư mục trống", "Empty folder") } }
            }
        }
        for ((n, d) in places) side.addView(text(n, 14f).apply { tag = d; gravity = Gravity.CENTER_VERTICAL; maxLines = 1; ellipsize = TextUtils.TruncateAt.END; setPadding(dp(12), 0, dp(8), 0); background = Look.press(dp(10).toFloat()); setOnClickListener { go(d) } }, LinearLayout.LayoutParams(-1, dp(40)))
        list.adapter = rows
        val tools = LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL
            addView(Glyph(context, Glyph.Kind.BACK, t("Lên một cấp", "Up one level")).apply { setOnClickListener { if (places.none { it.second.path == here.path }) here.parentFile?.let { go(it) } } }, LinearLayout.LayoutParams(dp(44), dp(44)))
            addView(Glyph(context, Glyph.Kind.PLUS, t("Thư mục mới", "New folder")).apply { setOnClickListener { asked(t("Thư mục mới", "New folder"), "") { n -> work(t("Không tạo được thư mục", "Could not create the folder")) { File(here, n).mkdir() } } } }, LinearLayout.LayoutParams(dp(44), dp(44)))
            addView(View(context), LinearLayout.LayoutParams(0, 1, 1f)); addView(paste, LinearLayout.LayoutParams(dp(130), dp(38)).apply { rightMargin = dp(12) }) }
        val right = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; addView(tools); addView(FrameLayout(context).apply { addView(list, FrameLayout.LayoutParams(-1, -1)); addView(none, FrameLayout.LayoutParams(-1, -1)) }, LinearLayout.LayoutParams(-1, 0, 1f)) }
        v.addView(LinearLayout(this).apply { addView(ScrollView(context).apply { isVerticalScrollBarEnabled = false; background = Look.round(0x1FFFFFFF, dp(18).toFloat()); addView(side) }, LinearLayout.LayoutParams(dp(156), -1).apply { setMargins(dp(10), 0, dp(8), dp(10)) }); addView(right, LinearLayout.LayoutParams(0, -1, 1f)) }, LinearLayout.LayoutParams(-1, 0, 1f))
        sheetBack = { if (places.any { it.second.path == here.path }) closeSheet() else here.parentFile?.let { go(it) } }
        v.tag = Runnable { go(here) }
        go(from)
    }
    private fun outside(f: File) { toast(t("Chưa mở được loại tệp này: ${f.extension.ifEmpty { f.name }}", "This file type can't be opened yet: ${f.extension.ifEmpty { f.name }}")) }

    // ---- thao tác ----
    private fun onScreen(e: MotionEvent): Boolean { // khung chạm phủ cả màn hình, tự đổi sang toạ độ của mặt vẽ
        if (e.actionMasked == MotionEvent.ACTION_DOWN) {
            if (pinned) { pinned = false; settle() }
            val x = (e.x - screen.left) * wide / maxOf(1, screen.width); val y = (e.y - screen.top) * high / maxOf(1, screen.height)
            wins.firstOrNull { !it.small && x >= it.l && x < it.r && y >= it.t && y < it.b }?.let { w -> if (y < w.t + 48) look(w)?.let { looks[w.h] = it } } // chạm thanh tiêu đề: có thể sắp đóng, giữ sẵn ảnh
        }
        if (!open) return false
        val c = MotionEvent.obtain(e); c.offsetLocation(-screen.left.toFloat(), -screen.top.toFloat()); val r = screen.dispatchTouchEvent(c); c.recycle(); return r
    }
    override fun onPause() {
        environment?.closePrompt()
        environment = null
        launch.clear()
        screen.releaseHardware()
        super.onPause()
    }
    override fun dispatchKeyEvent(e: KeyEvent): Boolean {
        if (e.keyCode == KeyEvent.KEYCODE_BACK || e.keyCode == KeyEvent.KEYCODE_VOLUME_UP || e.keyCode == KeyEvent.KEYCODE_VOLUME_DOWN || overlays.visible) return super.dispatchKeyEvent(e)
        if (e.keyCode == KeyEvent.KEYCODE_META_LEFT) { if (e.action == KeyEvent.ACTION_UP) openStart(); return true }
        return (open && screen.hardwareKey(e)) || super.dispatchKeyEvent(e)
    }
    @Deprecated("Legacy back handling enabled in manifest")
    override fun onBackPressed() {
        val s = sheet
        when { floating != null -> shut?.invoke(); s != null -> sheetBack?.invoke() ?: closeSheet(); !dockShown -> { pinned = true; settle() }; pinned -> { pinned = false; settle() }; wins.isEmpty() -> moveTaskToBack(true); else -> openWindows() }
    }

    // ---- vòng đời ----
    override fun onWindowFocusChanged(has: Boolean) {
        super.onWindowFocusChanged(has); if (!has) return
        if (Build.VERSION.SDK_INT >= 30) { window.setDecorFitsSystemWindows(false); window.insetsController?.apply { hide(WindowInsets.Type.systemBars()); systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE } }
        else @Suppress("DEPRECATION") { window.decorView.systemUiVisibility = View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or View.SYSTEM_UI_FLAG_LAYOUT_STABLE or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION }
    }
    override fun onNewIntent(i: Intent?) {
        super.onNewIntent(i)
        if (i != null && i.hasExtra(RUN)) {
            openingProgram = true
            openRequestedWindow(i)
        }
    }
    private fun openRequestedWindow(request: Intent) {
        val exe = request.getStringExtra(RUN)?.let(::File) ?: return
        request.removeExtra(RUN)
        if (request.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0) return
        val title = request.getStringExtra(WINDOW_TITLE) ?: Programs.tidy(exe.nameWithoutExtension)
        val args = request.getStringArrayExtra(PlayActivity.ARGS).orEmpty().toList()
        run(Program(title, exe, args), false)
    }
    private fun quiet() {
        watching = false
        watchTurn++
        if (listening) {
            unregisterReceiver(minute)
            unregisterReceiver(plug)
            listening = false
        }
        box.removeCallbacks(peek)
        epoch++
        paperVersion++
        worker.stop()
        images.stop()
    }

    private fun listen() {
        if (listening || !shown || dead || departure.leaving) return
        listening = true
        worker.start()
        images.start()
        synchronized(monitor) { watching = true; monitor.notifyAll() }
        registerReceiver(minute, IntentFilter(Intent.ACTION_TIME_TICK))
        registerReceiver(plug, IntentFilter(android.hardware.usb.UsbManager.ACTION_USB_DEVICE_ATTACHED).apply {
            addAction(android.hardware.usb.UsbManager.ACTION_USB_DEVICE_DETACHED)
        })
        registerReceiver(plug, IntentFilter(Intent.ACTION_MEDIA_MOUNTED).apply {
            addAction(Intent.ACTION_MEDIA_REMOVED)
            addAction(Intent.ACTION_MEDIA_UNMOUNTED)
            addAction(Intent.ACTION_MEDIA_BAD_REMOVAL)
            addDataScheme("file")
        })
        tick()
        refreshWindows()
        if (paperOf == null && !released) paper()
        box.post(peek)
    }

    override fun onStart() {
        super.onStart()
        departure.start()
        shown = true
        listen()
        if (released) {
            released = false
            paper()
            if (sheet != null && sheetName == "windows") openWindows()
            plugged?.invoke()
            fillDock()
            if (!ready) worker.execute { reload() }
            settle()
            for (v in listOf(wall, icons, widgets)) {
                v.visibility = if (wins.any { !it.small }) View.INVISIBLE else View.VISIBLE
                v.alpha = 1f
            }
        }
    }
    override fun onResume() {
        super.onResume()
        val early = departure.resume()
        if (early && !gameRunning()) toast(t("Game đã đóng trước khi hiện hình.", "The game closed before its first frame."))
        listen()
        val refresh = ready
        val explicitLaunch = openingProgram
        openingProgram = false
        worker.execute {
            if (refresh) reload()
            explainGameExit(explicitLaunch)
            PerformanceReports.flushIfPending(this)
        }
    }
    override fun onStop() {
        shown = false
        remember()
        releaseDesk()
        super.onStop()
        departure.stop()
    }
    private fun releaseDesk() {
        if (released) return
        released = true
        quiet()
        slide.halt()
        dock.translationY = if (dockShown) 0f else dock.height + dp(30).toFloat()
        for (view in listOf(wall, icons, widgets, bar, handle)) view.animate().cancel()
        waits.forEach { (pid, morph) ->
            Engine.deskDo(pid, FREE, 0, 0, 0, 0)
            morph.drop()
        }
        waits.clear()
        coming.values.forEach { it.drop() }
        coming.clear()
        plate?.releaseIcon()
        box.removeCallbacks(peek)
        leavingPlates.values.toList().forEach { it.first.drop() }
        leavingPlates.clear()
        fun clearImages(v: View) {
            if (v is ImageView) v.setImageDrawable(null)
            if (v is ViewGroup) for (i in 0 until v.childCount) clearImages(v.getChildAt(i))
        }
        sheet?.let { clearImages(it) }
        if (pageList?.adapter is Tiles) (pageList as? GridView)?.adapter = null
        icons.adapter = null
        strip.show(emptyList())
        spots.clear()
        programs = emptyList()
        dockKey = ""
        if (sheet == null) sheetBack = null
        if (sheet == null) plugged = null
        if (floating == null) shut = null
        wall.picture = null
        paperOf = null
        paperSoft = null
        if (open) synchronized(wallLock) { Engine.deskWall(null, 0, 0) }
        scene.release()
        looks.clear()
        pics.evictAll()
    }
    @Suppress("DEPRECATION")
    override fun onTrimMemory(level: Int) {
        super.onTrimMemory(level)
        if (level >= TRIM_MEMORY_RUNNING_LOW) {
            looks.clear()
            pics.evictAll()
        }
        if (!shown && level >= TRIM_MEMORY_UI_HIDDEN) releaseDesk()
    }
    override fun onDestroy() {
        if (Engine.listener === this) Engine.listener = null
        synchronized(monitor) { dead = true; monitor.notifyAll() }
        departure.destroy()
        quiet()
        library.destroy()
        if (isFinishing) { stopService(Intent(this, DeskKeep::class.java)); Engine.deskEnd() }
        super.onDestroy()
    }
}

/** Giữ các chương trình đang mở khi người dùng sang app khác. */
class DeskKeep : KeepService() {
    override val screen get() = DesktopActivity::class.java
    override fun onTaskRemoved(i: Intent?) {
        if (i?.component?.className != null && i.component?.className != screen.name) return
        stopSelf()
        Engine.deskEnd()
    }
}

/** Chương trình toàn màn hình vừa kết thúc: tự đóng ngay hoặc gặp lỗi thì nói rõ, đừng để người dùng đoán. */
internal fun Activity.explainGameExit(explicitLaunch: Boolean) {
    if (Build.VERSION.SDK_INT < 30) return
    val note = Store.lastRun(this); val exe = File(try { note.readText() } catch (_: IOException) { return }); val from = note.lastModified()
    val end = getSystemService(ActivityManager::class.java).getHistoricalProcessExitReasons(packageName, 0, 8).firstOrNull { it.processName.endsWith(":engine") && it.timestamp > from } ?: return
    note.delete()
    // A previous fullscreen exit must not block a different app on startup.
    if (explicitLaunch) return
    val secs = (end.timestamp - from) / 1000; val name = Programs.tidy(exe.nameWithoutExtension)
    val why = when (end.reason) {
        android.app.ApplicationExitInfo.REASON_LOW_MEMORY -> t("Máy hết RAM nên Android đã đóng chương trình. Đóng bớt app khác rồi mở lại.", "The phone ran out of memory, so Android closed the program. Close other apps and try again.")
        android.app.ApplicationExitInfo.REASON_CRASH_NATIVE, android.app.ApplicationExitInfo.REASON_CRASH, android.app.ApplicationExitInfo.REASON_ANR -> t("Chương trình gặp lỗi sau $secs giây.", "The program crashed after $secs seconds.")
        android.app.ApplicationExitInfo.REASON_SIGNALED -> if (end.status == 9) return else t("Chương trình gặp lỗi sau $secs giây.", "The program crashed after $secs seconds.")
        android.app.ApplicationExitInfo.REASON_EXIT_SELF -> { if (secs > 25 || end.status == 0) return; t("Chương trình tự đóng sau $secs giây.", "The program closed itself after $secs seconds.") }
        else -> return
    }
    val guard = if (end.reason == android.app.ApplicationExitInfo.REASON_EXIT_SELF)
        exe.parentFile?.listFiles()?.firstOrNull { it.isFile && it.name.endsWith(".sys", true) }?.name
    else null
    val more = if (guard == null) "" else "\n\n" + t(
        "Thư mục có tệp trình điều khiển Windows $guard. Chưa xác định chương trình có nạp tệp này hay vì sao chương trình thoát.",
        "The folder contains the Windows driver file $guard. Whether it was loaded and why the program exited are unknown."
    )
    runOnUiThread {
        if (!isFinishing && !isDestroyed) GlassDialog(this).setTitle(name).setMessage(why + more)
            .setPositiveButton(t("Đã hiểu", "OK"), null).show()
    }
}
