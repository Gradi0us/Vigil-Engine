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
import android.widget.BaseAdapter
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.GridView
import android.widget.HorizontalScrollView
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.PopupWindow
import android.widget.ScrollView
import android.widget.Switch
import android.widget.TextView
import android.widget.Toast
import com.vigil.engine.Look.t
import java.io.File
import java.io.IOException
import java.util.Calendar
import java.util.concurrent.Executors
import kotlin.concurrent.thread
import kotlin.math.abs
import kotlin.math.roundToInt

/** Một máy Windows: màn hình nền, thanh dưới, Start, Tệp. Tiến trình :desk giữ mặt bàn chung; mỗi chương trình là một tiến trình riêng, cửa sổ của chúng cùng hiện ở đây. */
@SuppressLint("SetTextI18n", "ClickableViewAccessibility")
class DesktopActivity : Activity(), SurfaceHolder.Callback, Engine.Listener {
    companion object {
        const val RUN = "run"                       // mở luôn EXE này
        private const val FRONT = 0; private const val SMALL = 1; private const val FULL = 2; private const val CLOSE = 3; private const val KILL = 4; private const val PLACE = 5
        fun size(c: Context): String { // màn hình ảo cùng tỉ lệ với máy, chiều cao theo cỡ người dùng chọn
            val m = c.resources.displayMetrics; val b = c.getSystemService(WindowManager::class.java).let { if (Build.VERSION.SDK_INT >= 30) it.maximumWindowMetrics.bounds else android.graphics.Rect(0, 0, m.widthPixels, m.heightPixels) }
            val high = intArrayOf(540, 640, 800)[Store.prefs(c).getInt("ban.co", 1).coerceIn(0, 2)]
            return "${maxOf(b.width(), b.height()) * high / minOf(b.width(), b.height()) / 8 * 8}x$high"
        }
    }
    private class Win(val h: Int, val pid: Int, val state: Int, val l: Int, val t: Int, val r: Int, val b: Int, val title: String) { val active get() = state and 1 != 0; val small get() = state and 2 != 0; val full get() = state and 4 != 0 }

    private lateinit var box: FrameLayout; private lateinit var screen: ScreenView; private lateinit var wall: WallView
    private lateinit var dock: LinearLayout; private lateinit var tasks: LinearLayout; private lateinit var start: Glyph; private lateinit var many: Glyph; private lateinit var handle: View
    private lateinit var icons: GridView
    private var sheet: View? = null; private var sheetName = ""; private var sheetBack: (() -> Unit)? = null; private var scrim: View? = null
    private var wide = 1280; private var high = 640; private var open = false; private var dead = false; private var ready = false
    private var wins = listOf<Win>(); private var programs = listOf<Program>(); private val owner = HashMap<Int, Program>()
    private var dockShown = true; private var pinned = false        // pinned: người dùng vừa kéo thanh lên
    private var leaving = false
    private val worker = Executors.newFixedThreadPool(2)
    private val pics = object : LruCache<String, Bitmap>(12 shl 20) { override fun sizeOf(k: String, v: Bitmap) = v.byteCount }

    private fun dp(v: Number) = (v.toFloat() * resources.displayMetrics.density).roundToInt()
    private fun toast(s: String) = Toast.makeText(this, s, Toast.LENGTH_LONG).show()
    private fun text(s: String, size: Float = 14f, color: Int = Look.TEXT, bold: Boolean = false) = TextView(this).apply { text = s; textSize = size; setTextColor(color); if (bold) typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL) }
    private fun lift(v: View, r: Float) { v.elevation = dp(10).toFloat(); v.outlineProvider = object : ViewOutlineProvider() { override fun getOutline(x: View, o: Outline) { o.setRoundRect(0, 0, x.width, x.height, r) } }; v.clipToOutline = true }

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        Engine.listener = this
        Regex("(\\d+)x(\\d+)").matchEntire(android.system.Os.getenv("VIGIL_SCREEN") ?: size(this))?.let { wide = it.groupValues[1].toInt(); high = it.groupValues[2].toInt() }
        window.attributes = window.attributes.apply { layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES }
        box = FrameLayout(this).apply { setBackgroundColor(Look.INK) }
        screen = ScreenView(this, wide, high); screen.holder.addCallback(this)
        val touch = View(this).apply { setOnTouchListener { _, e -> onScreen(e) } }
        wall = WallView(this)
        icons = GridView(this).apply {
            numColumns = GridView.AUTO_FIT; columnWidth = dp(96); stretchMode = GridView.NO_STRETCH; selector = ColorDrawable(0); isVerticalScrollBarEnabled = false
            setPadding(dp(28), dp(20), 0, dp(84)); clipToPadding = false; verticalSpacing = dp(8)
        }
        box.addView(screen, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER)); box.addView(touch, FrameLayout.LayoutParams(-1, -1))
        box.addView(wall, FrameLayout.LayoutParams(-1, -1)); box.addView(icons, FrameLayout.LayoutParams(-1, -1))
        makeDock()
        setContentView(box)
        icons.post { icons.layoutParams = icons.layoutParams.apply { width = (box.width * .5f).toInt() } }
        if (state == null) box.addView(BootView(this, { spot() }) { boot -> box.removeView(boot) }, FrameLayout.LayoutParams(-1, -1)) else ready = true
        try { startForegroundService(Intent(this, DeskKeep::class.java)) } catch (_: IllegalStateException) { }
        worker.execute { reload() }
    }
    private fun BootView(c: Context, home: () -> FloatArray?, done: (View) -> Unit): View { lateinit var v: BootView; v = com.vigil.engine.BootView(c, home) { box.post { done(v); ready = true } }; return v }
    private fun spot(): FloatArray? { if (start.width == 0) return null; val a = IntArray(2); val b = IntArray(2); start.getLocationInWindow(a); box.getLocationInWindow(b); return floatArrayOf(a[0] - b[0] + start.width / 2f, a[1] - b[1] + start.height / 2f, minOf(start.width, start.height).toFloat()) }
    private fun reload() { val p = Programs.find(this); runOnUiThread { programs = p; if (!dead) { icons.adapter = Tiles(p.take(18), dp(52), false); (sheet?.tag as? Runnable)?.run() } } }

    // ---- mặt vẽ và danh sách cửa sổ ----
    override fun surfaceCreated(h: SurfaceHolder) {}
    override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, k: Int) {
        Engine.surface(h.surface)
        if (open) return
        open = true
        val r = Engine.deskOpen(Store.root(this).path, Store.tmp(this).path, File(Store.results(this), "nhat-ky-ban.txt").path)
        if (r != 0 && r != -1) { toast(t("Không mở được máy Windows ($r)", "Could not start Windows ($r)")); return }
        paper()
        thread(name = "vigil-cua-so", isDaemon = true) {
            var seen = -1
            while (!dead) {
                seen = Engine.deskWait(seen, 60_000)
                val rows = Engine.deskRows()?.toString(Charsets.UTF_8)?.lines()?.mapNotNull { val f = it.split('\t', limit = 8); if (f.size < 8) null else Win(f[0].toLong().toInt(), f[1].toInt(), f[2].toInt(), f[3].toInt(), f[4].toInt(), f[5].toInt(), f[6].toInt(), f[7]) } ?: emptyList()
                runOnUiThread { if (!dead) show(rows) }
                Thread.sleep(70)                    // gộp những lần đổi dồn dập
            }
        }
        intent.getStringExtra(RUN)?.let { run(Program(Programs.tidy(File(it).nameWithoutExtension), File(it)), false) }
    }
    override fun surfaceDestroyed(h: SurfaceHolder) = Engine.surface(null)
    override fun rumble(pad: Int, low: Int, high: Int) {}
    override fun renew() {}
    private fun paper() { // bản dưới cửa sổ, cỡ màn hình ảo
        val w = wide; val h = high
        worker.execute { val b = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888); Look.wall(Canvas(b), w, h, Calendar.getInstance()); val px = IntArray(w * h); b.getPixels(px, 0, w, 0, 0, w, h); b.recycle(); Engine.deskWall(px, w, h) }
    }
    private val minute = object : BroadcastReceiver() { override fun onReceive(c: Context?, i: Intent?) { wall.invalidate(); if (open) paper(); clock?.text = now() } }
    private var clock: TextView? = null
    private fun now(): String = android.text.format.DateFormat.getTimeFormat(this).format(System.currentTimeMillis())

    private fun show(next: List<Win>) {
        val had = wins; wins = next
        val any = next.any { !it.small }
        if (any != had.any { !it.small }) for (v in listOf(wall, icons)) { // cửa sổ đầu tiên hiện: nhường chỗ cho ảnh ghép
            v.animate().cancel()
            if (any) v.animate().alpha(0f).setDuration(160).setInterpolator(Look.OUT).withEndAction { v.visibility = View.INVISIBLE } else { v.visibility = View.VISIBLE; v.animate().alpha(1f).setDuration(200).setInterpolator(Look.OUT).withEndAction(null) }
        }
        if (!any) pinned = false
        tasks.removeAllViews()
        val order = next.sortedBy { w -> had.indexOfFirst { it.h == w.h }.let { if (it < 0) 999 else taskOrder.indexOf(w.h).let { k -> if (k < 0) 998 else k } } }
        taskOrder = order.map { it.h }
        for (w in order) tasks.addView(task(w), LinearLayout.LayoutParams(dp(48), dp(48)))
        many.visibility = if (next.size > 1) View.VISIBLE else View.GONE
        settle()
    }
    private var taskOrder = listOf<Int>()
    private fun settle() { // thanh dưới tự ẩn khi có cửa sổ nằm dưới nó
        val top = high - dp(76) * high / maxOf(1, box.height)
        val covered = wins.any { !it.small && it.b > top && it.r > wide / 5 && it.l < wide * 4 / 5 }
        dockTo(!covered || pinned || sheet != null)
    }
    private fun dockTo(on: Boolean) {
        if (on == dockShown) return
        dockShown = on
        dock.animate().translationY(if (on) 0f else dock.height + dp(24).toFloat()).setDuration(if (on) 220 else 180).setInterpolator(Look.OUT)
        handle.animate().alpha(if (on) 0f else 1f).setDuration(160); handle.isClickable = !on
    }
    private fun picture(w: Win, view: ImageView) { val p = owner[w.pid]; if (p != null) icon(p, view) else view.setImageBitmap(Look.letter(w.title, dp(40))) }
    private fun icon(p: Program, view: ImageView, cover: Boolean = false) {
        val key = (if (cover && p.cover != null) "b:" else "i:") + p.exe.path; view.tag = key
        val had = pics.get(key); if (had != null) { view.setImageBitmap(had); return }
        view.setImageDrawable(null)
        worker.execute {
            val b = (if (cover) p.cover?.let { BitmapFactory.decodeFile(it.path, BitmapFactory.Options().apply { inJustDecodeBounds = true; BitmapFactory.decodeFile(it.path, this); inJustDecodeBounds = false; inSampleSize = maxOf(1, outWidth / dp(140)) }) } else null) ?: PeInfo.icon(p.exe, dp(52)) ?: Look.letter(p.name, dp(52))
            pics.put(key, b)
            runOnUiThread { if (view.tag == key) { view.setImageBitmap(b); view.alpha = 0f; view.animate().alpha(1f).setDuration(140) } }
        }
    }

    // ---- thanh dưới ----
    private fun makeDock() {
        dock = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL; setPadding(dp(8), dp(6), dp(8), dp(6)); background = Look.round(Look.PANEL, dp(20).toFloat(), Look.LINE, 1); lift(this, dp(20).toFloat()); isClickable = true }
        start = Glyph(this, Glyph.Kind.START, "Start").apply { setOnClickListener { if (sheet != null && sheetName == "start") closeSheet() else openStart() } }
        val files = Glyph(this, Glyph.Kind.FILES, t("Tệp", "Files")).apply { setOnClickListener { openFiles(Store.root(context)) } }
        tasks = LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL }
        many = Glyph(this, Glyph.Kind.WINDOWS, t("Mọi cửa sổ", "All windows")).apply { visibility = View.GONE; setOnClickListener { openWindows() } }
        val keys = Glyph(this, Glyph.Kind.KEYS, t("Bàn phím", "Keyboard")).apply { setOnClickListener { screen.requestFocus(); getSystemService(InputMethodManager::class.java).showSoftInput(screen, 0) } }
        clock = text(now(), 13f).apply { gravity = Gravity.CENTER; setPadding(dp(8), 0, dp(10), 0); fontFeatureSettings = "tnum" }
        val scroll = HorizontalScrollView(this).apply { isHorizontalScrollBarEnabled = false; addView(tasks) }
        for (v in listOf(start, files)) dock.addView(v, LinearLayout.LayoutParams(dp(48), dp(48)))
        dock.addView(scroll, LinearLayout.LayoutParams(-2, dp(48)))
        for (v in listOf(many, keys)) dock.addView(v, LinearLayout.LayoutParams(dp(48), dp(48)))
        dock.addView(clock, LinearLayout.LayoutParams(-2, dp(48)))
        box.addView(dock, FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply { bottomMargin = dp(12) })
        handle = object : View(this) { private val p = android.graphics.Paint(1); override fun onDraw(c: Canvas) { p.color = 0x99000000.toInt(); val x = width / 2f; val y = height - dp(9).toFloat(); c.drawRoundRect(x - dp(29), y - dp(3.5), x + dp(29), y + dp(3.5), dp(4).toFloat(), dp(4).toFloat(), p); p.color = 0xE6ECEEEE.toInt(); c.drawRoundRect(x - dp(28), y - dp(2.5), x + dp(28), y + dp(2.5), dp(3).toFloat(), dp(3).toFloat(), p) } }
        handle.alpha = 0f; handle.contentDescription = t("Hiện thanh dưới", "Show dock")
        handle.setOnTouchListener(object : View.OnTouchListener { // thanh bám ngón tay; vuốt quá nửa màn hình thì mở luôn Start
            var y0 = 0f; var speed: VelocityTracker? = null
            override fun onTouch(v: View, e: MotionEvent): Boolean {
                if (dockShown && speed == null) return false
                val away = dock.height + dp(24).toFloat()
                when (e.actionMasked) {
                    MotionEvent.ACTION_DOWN -> { y0 = e.rawY; speed = VelocityTracker.obtain(); dock.animate().cancel() }
                    MotionEvent.ACTION_MOVE -> dock.translationY = (away - (y0 - e.rawY)).let { if (it < 0) it * .25f else minOf(it, away) }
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
        box.addView(handle, FrameLayout.LayoutParams(dp(180), dp(28), Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL))
    }
    private fun task(w: Win): View {
        val f = FrameLayout(this).apply { contentDescription = w.title; background = Look.press(dp(12).toFloat()); if (w.active && !w.small) foreground = null }
        if (w.active && !w.small) f.background = Look.press(dp(12).toFloat(), Look.round(0x1FFFFFFF, dp(12).toFloat()))
        f.addView(ImageView(this).also { picture(w, it) }, FrameLayout.LayoutParams(dp(30), dp(30), Gravity.CENTER))
        f.addView(View(this).apply { background = Look.round(if (w.active && !w.small) Look.TEAL else 0x66ECEEEE, dp(2).toFloat()) }, FrameLayout.LayoutParams(dp(if (w.active && !w.small) 14 else 5), dp(3), Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply { bottomMargin = dp(2) })
        f.setOnClickListener { Engine.deskDo(w.h, if (w.active && !w.small) SMALL else FRONT, 0, 0, 0, 0); pinned = false; closeSheet() }
        f.setOnLongClickListener { windowMenu(f, w); true }
        return f
    }
    private fun windowMenu(at: View, w: Win) = menu(at, w.title, listOf(
        t("Nửa trái", "Left half") to { half(w, true) }, t("Nửa phải", "Right half") to { half(w, false) },
        (if (w.full) t("Thu về cỡ cũ", "Restore size") else t("Phóng to", "Maximize")) to { Engine.deskDo(w.h, FULL, 0, 0, 0, 0) },
        t("Đóng", "Close") to { Engine.deskDo(w.h, CLOSE, 0, 0, 0, 0) }), t("Buộc dừng", "Force stop") to { Engine.deskDo(w.h, KILL, 0, 0, 0, 0) })
    private fun half(w: Win, left: Boolean) { pinned = false; Engine.deskDo(w.h, PLACE, if (left) 0 else wide / 2, 0, if (left) wide / 2 else wide, high) }
    private fun menu(at: View, title: String?, rows: List<Pair<String, () -> Unit>>, danger: Pair<String, () -> Unit>? = null) {
        val list = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; background = Look.round(0xFF1D2427.toInt(), dp(14).toFloat(), Look.LINE, 1); setPadding(dp(6), dp(6), dp(6), dp(6)) }
        val pop = PopupWindow(list, dp(210), -2, true).apply { elevation = dp(12).toFloat(); isOutsideTouchable = true; animationStyle = android.R.style.Animation_Dialog }
        if (title != null) list.addView(text(title, 12f, Look.DIM).apply { maxLines = 1; ellipsize = TextUtils.TruncateAt.END; setPadding(dp(12), dp(6), dp(12), dp(6)) })
        for ((k, row) in (rows + listOfNotNull(danger)).withIndex()) list.addView(text(row.first, 15f, if (danger != null && k == rows.size) Look.RED else Look.TEXT).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(dp(12), 0, dp(12), 0); background = Look.press(dp(10).toFloat()); setOnClickListener { pop.dismiss(); row.second() } }, LinearLayout.LayoutParams(-1, dp(44)))
        list.measure(View.MeasureSpec.makeMeasureSpec(dp(210), View.MeasureSpec.EXACTLY), 0)
        val p = IntArray(2); at.getLocationInWindow(p); val h = list.measuredHeight
        val y = if (p[1] - h - dp(8) > dp(8)) p[1] - h - dp(8) else minOf(p[1] + at.height + dp(4), box.height - h - dp(8)).coerceAtLeast(dp(8))
        pop.showAtLocation(box, Gravity.TOP or Gravity.LEFT, (p[0] + at.width / 2 - dp(105)).coerceIn(dp(8), maxOf(dp(8), box.width - dp(218))), y)
    }

    // ---- mở chương trình ----
    private fun run(p: Program, forced: Boolean? = null) {
        closeSheet(); pinned = false
        if (!p.exe.canRead()) { toast(t("Không đọc được ${p.exe.name}", "Cannot read ${p.exe.name}")); return }
        worker.execute {
            val full = forced ?: Store.prefs(this).let { s -> if (s.contains("man." + p.exe.path)) s.getBoolean("man." + p.exe.path, false) else PeInfo.usesGpu(p.exe) }
            runOnUiThread { if (full) alone(p) else window(p) }
        }
    }
    private fun window(p: Program) {
        val pid = Engine.deskRun(p.exe.path, p.args.toTypedArray(), Store.flags(this).joinToString(" "))
        if (pid <= 0) { toast(t("Không mở được ${p.name} ($pid)", "Could not open ${p.name} ($pid)")); return }
        owner[pid] = p
    }
    private fun alone(p: Program) { // GPU vẽ thẳng lên màn hình: nhanh nhất cho game
        try { startActivity(Launch.intent(this, p.exe, p.args)) } catch (e: IOException) { toast(e.message ?: "?"); return }
        leaving = true
    }

    // ---- các tấm nổi ----
    private fun openSheet(name: String, w: Int, h: Int, fill: (LinearLayout) -> Unit) {
        val again = sheet != null; dropSheet()
        val s = View(this).apply { setBackgroundColor(0x66000000); setOnClickListener { closeSheet() } }
        val v = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; background = Look.round(Look.PANEL, dp(22).toFloat(), Look.LINE, 1); lift(this, dp(22).toFloat()); isClickable = true }
        sheetName = name; sheetBack = null; fill(v)
        val at = box.indexOfChild(handle)
        box.addView(s, at.coerceAtLeast(0), FrameLayout.LayoutParams(-1, -1)); box.addView(v, at.coerceAtLeast(0) + 1, FrameLayout.LayoutParams(minOf(w, box.width - dp(24)), minOf(h, box.height - dp(100)), Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply { bottomMargin = dp(84) })
        dock.bringToFront(); sheet = v; scrim = s
        if (!again) { s.alpha = 0f; s.animate().alpha(1f).setDuration(200); v.pivotY = minOf(h, box.height - dp(100)).toFloat(); v.pivotX = minOf(w, box.width - dp(24)) / 2f; v.scaleX = .96f; v.scaleY = .96f; v.translationY = dp(20).toFloat(); v.alpha = 0f; v.animate().alpha(1f).scaleX(1f).scaleY(1f).translationY(0f).setDuration(240).setInterpolator(Look.OUT) }
        settle()
    }
    private fun dropSheet() { sheet?.let { box.removeView(it) }; scrim?.let { box.removeView(it) }; sheet = null; scrim = null }
    private fun closeSheet() {
        val v = sheet ?: return; val s = scrim; sheet = null; scrim = null
        getSystemService(InputMethodManager::class.java).hideSoftInputFromWindow(box.windowToken, 0)
        s?.isClickable = false; s?.animate()?.alpha(0f)?.setDuration(150)
        v.animate().alpha(0f).translationY(dp(12).toFloat()).setDuration(150).setInterpolator(Look.OUT).withEndAction { box.removeView(v); s?.let { box.removeView(it) } }
        settle()
    }
    private inner class Tiles(val list: List<Program>, val size: Int, val covers: Boolean) : BaseAdapter() {
        override fun getCount() = list.size; override fun getItem(i: Int) = list[i]; override fun getItemId(i: Int) = i.toLong()
        override fun getView(i: Int, old: View?, parent: ViewGroup?): View {
            val v = old as? LinearLayout ?: LinearLayout(this@DesktopActivity).apply {
                orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER_HORIZONTAL; setPadding(dp(4), dp(8), dp(4), dp(6)); background = Look.press(dp(14).toFloat())
                addView(ImageView(context).apply { scaleType = ImageView.ScaleType.CENTER_CROP; outlineProvider = object : ViewOutlineProvider() { override fun getOutline(x: View, o: Outline) { o.setRoundRect(0, 0, x.width, x.height, dp(11).toFloat()) } }; clipToOutline = true }, LinearLayout.LayoutParams(size, size))
                addView(text("", 12.5f).apply { gravity = Gravity.CENTER_HORIZONTAL; maxLines = 2; ellipsize = TextUtils.TruncateAt.END; setPadding(0, dp(6), 0, 0) }, LinearLayout.LayoutParams(-1, -2))
            }
            val p = list[i]; icon(p, v.getChildAt(0) as ImageView, true); (v.getChildAt(1) as TextView).text = p.name
            v.setOnClickListener { run(p) }; v.setOnLongClickListener { programMenu(v, p); true }
            return v
        }
    }
    private fun programMenu(at: View, p: Program) {
        val key = "man." + p.exe.path
        fun keep(full: Boolean) { Store.prefs(this).edit().putBoolean(key, full).apply(); run(p, full) }
        menu(at, p.name, listOf(t("Mở trong cửa sổ", "Open in a window") to { keep(false) }, t("Mở toàn màn hình", "Open full screen") to { keep(true) }, t("Tới thư mục", "Show folder") to { openFiles(p.exe.parentFile ?: Store.root(this)) }))
    }
    private fun openStart(): Unit = openSheet("start", dp(640), dp(520)) { v ->
        val grid = GridView(this).apply { numColumns = GridView.AUTO_FIT; columnWidth = dp(96); stretchMode = GridView.STRETCH_SPACING_UNIFORM; selector = ColorDrawable(0); verticalSpacing = dp(6); isVerticalScrollBarEnabled = false; clipToPadding = false; setPadding(dp(14), dp(4), dp(14), dp(10)) }
        val none = text("", 14f, Look.DIM).apply { gravity = Gravity.CENTER; setPadding(dp(40), 0, dp(40), 0); setLineSpacing(0f, 1.25f) }
        val find = EditText(this).apply { hint = t("Tìm chương trình", "Search programs"); setHintTextColor(Look.DIM); setTextColor(Look.TEXT); textSize = 15f; background = Look.round(0x14FFFFFF, dp(12).toFloat()); setPadding(dp(14), 0, dp(14), 0); setSingleLine(); inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS; imeOptions = android.view.inputmethod.EditorInfo.IME_FLAG_NO_FULLSCREEN or android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI }
        val fill = Runnable {
            val q = find.text.toString().trim(); val some = programs.filter { it.name.contains(q, true) }
            grid.adapter = Tiles(some, dp(56), true); grid.visibility = if (some.isEmpty()) View.GONE else View.VISIBLE; none.visibility = if (some.isEmpty()) View.VISIBLE else View.GONE
            none.text = if (q.isNotEmpty()) t("Không có chương trình nào tên “$q”", "No program named “$q”") else t("Chưa có chương trình nào. Mở Tệp, tới thư mục có tệp EXE và chạm vào nó.", "No programs yet. Open Files, go to a folder with an EXE and tap it.")
        }
        v.tag = fill
        find.addTextChangedListener(object : TextWatcher { override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}; override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}; override fun afterTextChanged(s: Editable?) = fill.run() })
        v.addView(find, LinearLayout.LayoutParams(-1, dp(44)).apply { setMargins(dp(16), dp(16), dp(16), dp(8)) })
        v.addView(FrameLayout(this).apply { addView(grid, FrameLayout.LayoutParams(-1, -1)); addView(none, FrameLayout.LayoutParams(-1, -1)) }, LinearLayout.LayoutParams(-1, 0, 1f))
        v.addView(View(this).apply { setBackgroundColor(Look.LINE) }, LinearLayout.LayoutParams(-1, 1))
        v.addView(LinearLayout(this).apply {
            gravity = Gravity.CENTER_VERTICAL; setPadding(dp(10), dp(4), dp(10), dp(4))
            fun add(k: Glyph.Kind, s: String, act: () -> Unit) = addView(LinearLayout(context).apply { gravity = Gravity.CENTER_VERTICAL; background = Look.press(dp(12).toFloat()); setPadding(dp(4), 0, dp(14), 0); contentDescription = s; addView(Glyph(context, k, s).apply { isClickable = false; background = null; importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO }, LinearLayout.LayoutParams(dp(38), dp(44))); addView(text(s, 14f)); setOnClickListener { act() } }, LinearLayout.LayoutParams(-2, dp(44)))
            add(Glyph.Kind.FILES, t("Tệp", "Files")) { openFiles(Store.root(context)) }
            add(Glyph.Kind.GEAR, t("Cài đặt", "Settings")) { openSettings() }
            addView(View(context), LinearLayout.LayoutParams(0, 1, 1f))
            add(Glyph.Kind.POWER, t("Tắt máy", "Shut down")) { shutDown() }
        }, LinearLayout.LayoutParams(-1, dp(56)))
        fill.run()
    }
    private var asked = 0L
    private fun shutDown() {
        if (wins.isNotEmpty() && System.currentTimeMillis() - asked > 4000) { asked = System.currentTimeMillis(); toast(t("${wins.size} cửa sổ đang mở. Bấm Tắt máy lần nữa để đóng hết", "${wins.size} windows are open. Tap Shut down again to close them")); return }
        val v = View(this).apply { setBackgroundColor(Color.BLACK); alpha = 0f; isClickable = true }; box.addView(v, FrameLayout.LayoutParams(-1, -1)); v.elevation = dp(40).toFloat()
        v.animate().alpha(1f).setDuration(220).withEndAction { finishAndRemoveTask() }
    }
    private fun openWindows(): Unit = openSheet("windows", box.width - dp(24), dp(300)) { v ->
        v.addView(text(t("Cửa sổ đang mở", "Open windows"), 15f, Look.TEXT, true).apply { setPadding(dp(20), dp(14), dp(20), dp(2)) })
        val row = LinearLayout(this).apply { setPadding(dp(12), dp(6), dp(12), dp(12)); clipChildren = false; clipToPadding = false }
        for (w in wins) {
            val tw = dp(230); val th = dp(140); val aw = maxOf(1, w.r - w.l); val ah = maxOf(1, w.b - w.t); val k = minOf(tw.toFloat() / aw, th.toFloat() / ah); val pw = maxOf(1, (aw * k).toInt()); val ph = maxOf(1, (ah * k).toInt())
            val pic = ImageView(this).apply { scaleType = ImageView.ScaleType.FIT_CENTER; background = Look.round(0xFF0E1214.toInt(), dp(12).toFloat()); clipToOutline = true }
            worker.execute { val px = IntArray(pw * ph); if (Engine.deskThumb(w.h, px, pw, ph)) { val b = Bitmap.createBitmap(px, pw, ph, Bitmap.Config.RGB_565); runOnUiThread { pic.setImageBitmap(b) } } }
            val card = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; contentDescription = w.title; addView(pic, LinearLayout.LayoutParams(tw, th)); addView(LinearLayout(context).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(dp(2), dp(8), 0, 0); addView(ImageView(context).also { picture(w, it) }, LinearLayout.LayoutParams(dp(20), dp(20))); addView(text(w.title, 13f).apply { maxLines = 1; ellipsize = TextUtils.TruncateAt.END; setPadding(dp(8), 0, dp(8), 0) }, LinearLayout.LayoutParams(tw - dp(24), -2)) }) }
            card.setOnTouchListener(object : View.OnTouchListener { // vuốt lên để đóng, bám ngón tay
                var x0 = 0f; var y0 = 0f; var pull = false; val slop = ViewConfiguration.get(this@DesktopActivity).scaledTouchSlop; var speed: VelocityTracker? = null
                override fun onTouch(c: View, e: MotionEvent): Boolean {
                    val up = y0 - e.rawY
                    when (e.actionMasked) {
                        MotionEvent.ACTION_DOWN -> { x0 = e.rawX; y0 = e.rawY; pull = false; speed = VelocityTracker.obtain(); c.animate().cancel() }
                        MotionEvent.ACTION_MOVE -> { if (!pull && up > slop && up > abs(e.rawX - x0)) { pull = true; c.parent.requestDisallowInterceptTouchEvent(true) }; if (pull) { c.translationY = if (up > 0) -up else -up * .2f; c.alpha = (1 - up / dp(220)).coerceIn(.2f, 1f) } }
                        MotionEvent.ACTION_UP -> { speed?.computeCurrentVelocity(1000); val v0 = -(speed?.yVelocity ?: 0f); speed?.recycle(); speed = null
                            if (!pull) { closeSheet(); Engine.deskDo(w.h, FRONT, 0, 0, 0, 0) } else if (up > dp(80) || v0 > dp(500)) { Engine.deskDo(w.h, CLOSE, 0, 0, 0, 0); c.animate().translationY(-dp(260).toFloat()).alpha(0f).setDuration(180).setInterpolator(Look.OUT).withEndAction { row.removeView(c); if (row.childCount == 0) closeSheet() } } else c.animate().translationY(0f).alpha(1f).setDuration(220).setInterpolator(Look.OUT) }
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
    private fun openSettings(): Unit = openSheet("settings", dp(520), dp(440)) { v ->
        head(v, t("Cài đặt", "Settings")) { openStart() }
        val list = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(20), 0, dp(20), dp(16)) }
        fun line(a: String, b: String, right: View) = list.addView(LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(0, dp(10), 0, dp(10)); addView(LinearLayout(context).apply { orientation = LinearLayout.VERTICAL; addView(text(a, 15f)); if (b.isNotEmpty()) addView(text(b, 12.5f, Look.DIM).apply { setPadding(0, dp(2), dp(12), 0); setLineSpacing(0f, 1.15f) }) }, LinearLayout.LayoutParams(0, -2, 1f)); addView(right) })
        @Suppress("DEPRECATION") line(t("Hiệu năng cao", "High performance"), t("Chương trình mở sau đó chạy nhanh hơn, máy ấm hơn.", "Programs opened from now on run faster and warmer."), Switch(this).apply { isChecked = Store.fast(context); setOnCheckedChangeListener { _, on -> Store.setFast(context, on) } })
        val sizes = LinearLayout(this).apply { background = Look.round(0x14FFFFFF, dp(12).toFloat()); setPadding(dp(3), dp(3), dp(3), dp(3)) }
        val was = Store.prefs(this).getInt("ban.co", 1)
        fun pick(now: Int) { sizes.removeAllViews(); listOf(t("Lớn", "Large"), t("Vừa", "Medium"), t("Nhỏ", "Small")).forEachIndexed { i, s -> sizes.addView(text(s, 13.5f, if (i == now) Look.INK else Look.TEXT).apply { gravity = Gravity.CENTER; background = Look.press(dp(9).toFloat(), if (i == now) Look.round(Look.TEAL, dp(9).toFloat()) else null); setOnClickListener { Store.prefs(context).edit().putInt("ban.co", i).apply(); pick(i); if (i != was) toast(t("Cỡ mới có tác dụng ở lần mở máy sau", "The new size applies next time you start")) } }, LinearLayout.LayoutParams(dp(58), dp(38))) } }
        pick(was); line(t("Cỡ chữ và cửa sổ", "Text and window size"), "", sizes)
        val m = ActivityManager.MemoryInfo().also { getSystemService(ActivityManager::class.java).getMemoryInfo(it) }
        line(t("Bộ nhớ", "Memory"), t("Còn trống %.1f GB trên %.1f GB", "%.1f GB free of %.1f GB").format(m.availMem / 1073741824f, m.totalMem / 1073741824f), View(this))
        val d = android.os.StatFs(filesDir.path); line(t("Ổ C:", "Drive C:"), t("Còn trống %.0f GB", "%.0f GB free").format(d.availableBytes / 1073741824f), View(this))
        line(t("Máy này", "This PC"), "${Build.MODEL}, Android ${Build.VERSION.RELEASE}, Vigil Engine, $wide × $high", View(this))
        v.addView(ScrollView(this).apply { addView(list) }, LinearLayout.LayoutParams(-1, 0, 1f))
    }
    private fun head(v: LinearLayout, title: String, back: (() -> Unit)?): TextView {
        val label = text(title, 16f, Look.TEXT, true).apply { maxLines = 1; ellipsize = TextUtils.TruncateAt.START }
        v.addView(LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(dp(if (back == null) 20 else 8), dp(8), dp(8), dp(4)); if (back != null) addView(Glyph(context, Glyph.Kind.BACK, t("Quay lại", "Back")).apply { setOnClickListener { back() } }, LinearLayout.LayoutParams(dp(44), dp(44))); addView(label, LinearLayout.LayoutParams(0, -2, 1f)); addView(Glyph(context, Glyph.Kind.CLOSE, t("Đóng", "Close")).apply { setOnClickListener { closeSheet() } }, LinearLayout.LayoutParams(dp(44), dp(44))) })
        return label
    }

    // ---- Tệp ----
    private fun openFiles(from: File): Unit = openSheet("files", dp(760), dp(560)) { v ->
        var here = from; var held: Pair<File, Boolean>? = null; lateinit var go: (File) -> Unit
        val places = listOf(t("Ổ C:", "Drive C:") to Store.root(this), t("Game", "Games") to Store.games(this), t("Từ máy tính", "From computer") to Store.outside(this), t("Điện thoại", "Phone") to android.os.Environment.getExternalStorageDirectory()) + Store.folders(this).map { it.name to it }
        val label = head(v, "", null)
        val list = ListView(this).apply { divider = null; isVerticalScrollBarEnabled = false; selector = ColorDrawable(0); setPadding(dp(4), 0, dp(10), dp(10)); clipToPadding = false }
        val none = text("", 14f, Look.DIM).apply { gravity = Gravity.CENTER; setPadding(dp(30), 0, dp(30), 0) }
        val side = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(10), 0, dp(6), dp(10)) }
        val paste = text(t("Dán vào đây", "Paste here"), 14f, Look.INK, true).apply { gravity = Gravity.CENTER; background = Look.press(dp(12).toFloat(), Look.round(Look.TEAL, dp(12).toFloat())); visibility = View.GONE }
        val name = { f: File -> places.filter { f.path == it.second.path || f.path.startsWith(it.second.path + "/") }.maxByOrNull { it.second.path.length }?.let { it.first + f.path.removePrefix(it.second.path).replace("/", " › ") } ?: f.path }
        fun work(say: String, act: () -> Boolean) { worker.execute { val ok = try { act() } catch (_: IOException) { false } catch (_: SecurityException) { false }; runOnUiThread { if (!ok) toast(say); go(here) } } }
        fun asked(title: String, was: String, act: (String) -> Unit) {
            val e = EditText(this).apply { setText(was); setSingleLine(); setSelection(was.length); imeOptions = android.view.inputmethod.EditorInfo.IME_FLAG_NO_FULLSCREEN or android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI }
            android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert).setTitle(title).setView(FrameLayout(this).apply { setPadding(dp(20), dp(4), dp(20), 0); addView(e) }).setPositiveButton(t("Xong", "Done")) { _, _ -> val s = e.text.toString().trim(); if (s.isEmpty() || s == "." || s == ".." || s.any { it in "\\/:*?\"<>|" }) toast(t("Tên không dùng được: \\ / : * ? \" < > |", "A name can't contain \\ / : * ? \" < > |")) else act(s) }.setNegativeButton(t("Thôi", "Cancel"), null).show()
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
                val f = files[i]; val dir = f.isDirectory; val exe = f.name.endsWith(".exe", true)
                val r = LinearLayout(this@DesktopActivity).apply { gravity = Gravity.CENTER_VERTICAL; background = Look.press(dp(12).toFloat()); setPadding(dp(8), 0, dp(12), 0); minimumHeight = dp(50) }
                r.addView(if (exe) ImageView(r.context).also { icon(Program(f.name, f), it) } else Glyph(r.context, if (dir) Glyph.Kind.FOLDER else Glyph.Kind.FILE, "").apply { isClickable = false; background = null; tint = if (dir) Look.TEAL else Look.DIM }, LinearLayout.LayoutParams(dp(30), dp(30)))
                r.addView(text(f.name, 14.5f).apply { maxLines = 1; ellipsize = TextUtils.TruncateAt.MIDDLE; setPadding(dp(12), 0, dp(12), 0) }, LinearLayout.LayoutParams(0, -2, 1f))
                if (!dir) r.addView(text(android.text.format.Formatter.formatShortFileSize(r.context, f.length()), 12.5f, Look.DIM).apply { fontFeatureSettings = "tnum" })
                r.setOnClickListener { if (dir) go(f) else if (exe) run(Program(Programs.tidy(f.nameWithoutExtension), f)) else outside(f) }
                r.setOnLongClickListener {
                    menu(r, f.name, listOfNotNull(if (exe) t("Mở trong cửa sổ", "Open in a window") to { run(Program(Programs.tidy(f.nameWithoutExtension), f), false) } else null, if (exe) t("Mở toàn màn hình", "Open full screen") to { run(Program(Programs.tidy(f.nameWithoutExtension), f), true) } else null,
                        t("Chép", "Copy") to { held = f to false; paste.visibility = View.VISIBLE }, t("Cắt", "Cut") to { held = f to true; paste.visibility = View.VISIBLE }, t("Đổi tên", "Rename") to { asked(t("Đổi tên", "Rename"), f.name) { n -> work(t("Không đổi tên được", "Could not rename")) { File(f.parentFile, n).let { !it.exists() && f.renameTo(it) } } } }),
                        t("Xoá", "Delete") to { android.app.AlertDialog.Builder(this@DesktopActivity, android.R.style.Theme_DeviceDefault_Dialog_Alert).setTitle(t("Xoá ${f.name}?", "Delete ${f.name}?")).setMessage(t("Không lấy lại được.", "This can't be undone.")).setPositiveButton(t("Xoá", "Delete")) { _, _ -> work(t("Không xoá được hết ${f.name}", "Could not delete all of ${f.name}")) { f.deleteRecursively() } }.setNegativeButton(t("Giữ lại", "Keep"), null).show() })
                    true
                }
                return r
            }
        }
        go = { d ->
            here = d; label.text = name(d)
            for (i in 0 until side.childCount) (side.getChildAt(i) as? TextView)?.let { x -> (x.tag as? File)?.let { x.setTextColor(if (it.path == d.path) Look.TEAL else Look.TEXT) } }
            worker.execute {
                val all = d.listFiles(); val sorted = all?.filter { !it.name.startsWith(".") }?.sortedWith(compareBy({ !it.isDirectory }, { it.name.lowercase() })) ?: emptyList()
                runOnUiThread { if (here == d) { rows.files = sorted; rows.notifyDataSetChanged(); none.visibility = if (sorted.isEmpty()) View.VISIBLE else View.GONE; none.text = if (all == null) t("Chưa có quyền đọc thư mục này. Cấp quyền truy cập mọi tệp cho app.", "This folder can't be read. Allow the app to access all files.") else t("Thư mục trống", "Empty folder") } }
            }
        }
        for ((n, d) in places) side.addView(text(n, 14f).apply { tag = d; gravity = Gravity.CENTER_VERTICAL; maxLines = 1; ellipsize = TextUtils.TruncateAt.END; setPadding(dp(12), 0, dp(8), 0); background = Look.press(dp(10).toFloat()); setOnClickListener { go(d) } }, LinearLayout.LayoutParams(-1, dp(44)))
        list.adapter = rows
        val tools = LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL
            addView(Glyph(context, Glyph.Kind.BACK, t("Lên một cấp", "Up one level")).apply { setOnClickListener { if (places.none { it.second.path == here.path }) here.parentFile?.let { go(it) } } }, LinearLayout.LayoutParams(dp(44), dp(44)))
            addView(Glyph(context, Glyph.Kind.PLUS, t("Thư mục mới", "New folder")).apply { setOnClickListener { asked(t("Thư mục mới", "New folder"), "") { n -> work(t("Không tạo được thư mục", "Could not create the folder")) { File(here, n).mkdir() } } } }, LinearLayout.LayoutParams(dp(44), dp(44)))
            addView(View(context), LinearLayout.LayoutParams(0, 1, 1f)); addView(paste, LinearLayout.LayoutParams(dp(130), dp(38)).apply { rightMargin = dp(12) }) }
        val right = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; addView(tools); addView(FrameLayout(context).apply { addView(list, FrameLayout.LayoutParams(-1, -1)); addView(none, FrameLayout.LayoutParams(-1, -1)) }, LinearLayout.LayoutParams(-1, 0, 1f)) }
        v.addView(LinearLayout(this).apply { addView(ScrollView(context).apply { isVerticalScrollBarEnabled = false; addView(side) }, LinearLayout.LayoutParams(dp(150), -1)); addView(right, LinearLayout.LayoutParams(0, -1, 1f)) }, LinearLayout.LayoutParams(-1, 0, 1f))
        sheetBack = { if (places.any { it.second.path == here.path }) closeSheet() else here.parentFile?.let { go(it) } }
        go(from)
    }
    private fun outside(f: File) { toast(t("Chưa mở được loại tệp này: ${f.extension.ifEmpty { f.name }}", "This file type can't be opened yet: ${f.extension.ifEmpty { f.name }}")) }

    // ---- thao tác ----
    private fun onScreen(e: MotionEvent): Boolean { // khung chạm phủ cả màn hình, tự đổi sang toạ độ của mặt vẽ
        if (e.actionMasked == MotionEvent.ACTION_DOWN && pinned) { pinned = false; settle() }
        val c = MotionEvent.obtain(e); c.offsetLocation(-screen.left.toFloat(), -screen.top.toFloat()); val r = screen.dispatchTouchEvent(c); c.recycle(); return r
    }
    override fun dispatchKeyEvent(e: KeyEvent): Boolean {
        if (e.keyCode == KeyEvent.KEYCODE_BACK || e.keyCode == KeyEvent.KEYCODE_VOLUME_UP || e.keyCode == KeyEvent.KEYCODE_VOLUME_DOWN || sheet != null) return super.dispatchKeyEvent(e)
        if (e.keyCode == KeyEvent.KEYCODE_META_LEFT) { if (e.action == KeyEvent.ACTION_UP) openStart(); return true }
        return ((e.action == KeyEvent.ACTION_DOWN || e.action == KeyEvent.ACTION_UP) && Engine.key(e.keyCode, e.action == KeyEvent.ACTION_DOWN)) || super.dispatchKeyEvent(e)
    }
    @Deprecated("app đã xin giữ cách này trong manifest")
    override fun onBackPressed() {
        val s = sheet
        when { s != null -> sheetBack?.invoke() ?: closeSheet(); !dockShown -> { pinned = true; settle() }; pinned -> { pinned = false; settle() }; wins.isEmpty() -> moveTaskToBack(true); else -> openWindows() }
    }

    // ---- vòng đời ----
    override fun onWindowFocusChanged(has: Boolean) {
        super.onWindowFocusChanged(has); if (!has) return
        if (Build.VERSION.SDK_INT >= 30) { window.setDecorFitsSystemWindows(false); window.insetsController?.apply { hide(WindowInsets.Type.systemBars()); systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE } }
        else @Suppress("DEPRECATION") { window.decorView.systemUiVisibility = View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or View.SYSTEM_UI_FLAG_LAYOUT_STABLE or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION }
    }
    override fun onNewIntent(i: Intent?) { super.onNewIntent(i); i?.getStringExtra(RUN)?.let { run(Program(Programs.tidy(File(it).nameWithoutExtension), File(it)), false) } }
    override fun onStart() { super.onStart(); leaving = false; registerReceiver(minute, IntentFilter(Intent.ACTION_TIME_TICK)); wall.invalidate(); clock?.text = now(); if (ready) worker.execute { reload() } }
    override fun onStop() {
        unregisterReceiver(minute); super.onStop()
        if (leaving) box.postDelayed({ if (leaving && Engine.deskAlive() == 0) { stopService(Intent(this, DeskKeep::class.java)); android.os.Process.killProcess(android.os.Process.myPid()) } }, 2000) // vào game một mình: trả hết RAM của màn hình nền, Android dựng lại khi quay về
    }
    override fun onTrimMemory(level: Int) { super.onTrimMemory(level); if (level >= TRIM_MEMORY_UI_HIDDEN) pics.evictAll() }
    override fun onDestroy() {
        dead = true; worker.shutdown()
        if (isFinishing) { stopService(Intent(this, DeskKeep::class.java)); Engine.deskEnd() }
        super.onDestroy()
    }
}

/** Giữ các chương trình đang mở khi người dùng sang app khác. */
class DeskKeep : KeepService() {
    override val screen get() = DesktopActivity::class.java
    override fun onTaskRemoved(i: Intent?) { stopSelf(); Engine.deskEnd() }
}
