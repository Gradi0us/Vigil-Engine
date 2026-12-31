package com.vigil.engine.ui.shell

import com.vigil.engine.*
import android.graphics.Bitmap
import android.view.Gravity
import android.view.View
import android.widget.*
import com.vigil.engine.ui.glass.*
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.*
import com.vigil.engine.ui.apps.*
import android.view.PixelCopy
import android.os.Handler
import android.os.Looper
import android.widget.FrameLayout.LayoutParams

internal class Wallpaper(private val a: DesktopActivity, private val root: FrameLayout) {
    private val worker get() = a.shelf.worker
    private val screen get() = a.screen
    private val wide get() = a.wide
    private val high get() = a.high
    private val scene get() = a.scene
    private val wall = WallView(a)
    private val layer = FrameLayout(a)
    private val clock = label(a, Type.TITLE * 2, 500)
    private val date = label(a, Type.BODY, 600)
    private val stats = UsageRings(a)
    private val icons = GridView(a)
    private val widgets = ArrayList<View>(2)
    private val bitmap = BitmapBackdrop(root)
    val behind = StackBackdrop(bitmap)
    private var paperOf: Bitmap? = null
    private var guests = false
    private var pending: Core.Job? = null
    private fun dp(n: Number) = Ui.px(a, n)
    init {
        root.addView(layer, -1, -1)
        layer.addView(wall, -1, -1)
        val info = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_VERTICAL
            for (line in arrayOf(date, clock)) {
                line.maxLines = 1
                line.ellipsize = android.text.TextUtils.TruncateAt.END
                line.setAutoSizeTextTypeUniformWithConfiguration(minOf(dp(Type.NOTE), line.textSize.toInt() - 1), line.textSize.toInt(), 1,
                    android.util.TypedValue.COMPLEX_UNIT_PX)
                addView(line, -1, if (line === date) dp(22) else dp(52))
                line.gravity = Gravity.CENTER_VERTICAL
            }
        }
        fun widget(top: Int, height: Int, child: View) {
            val pane = GlassPane(a, GlassStyle.PANEL, bitmap)
            widgets.add(pane)
            val pad = dp(16)
            pane.addView(child, LayoutParams(-1, -1).apply { setMargins(pad, pad, pad, pad) })
            layer.addView(pane, LayoutParams(dp(220), dp(height)).apply {
                leftMargin = dp(28)
                topMargin = dp(top)
            })
        }
        widget(52, 106, info)
        widget(170, 92, stats)
        icons.apply {
            layoutDirection = View.LAYOUT_DIRECTION_LTR
            verticalSpacing = dp(4)
            setPadding(0, dp(44), dp(16), dp(70))
            addOnLayoutChangeListener { _, l, t, r, b, ol, ot, or, ob ->
                if (r-l != or-ol || b-t != ob-ot) refresh()
            }
            selector = android.graphics.drawable.ColorDrawable()
        }
        layer.addView(icons, LayoutParams(dp(496), -1, Gravity.END))
    }
    fun insets(left: Int, right: Int) {
        for (view in widgets) {
            val lp = view.layoutParams as LayoutParams
            val x = maxOf(dp(28), left + dp(8))
            if (lp.leftMargin != x) { lp.leftMargin = x; view.requestLayout() }
        }
        val space = maxOf(dp(16), right + dp(8))
        if (icons.paddingRight != space) {
            icons.setPadding(0, dp(44), space, dp(70))
            if (icons.width > 0) refresh()
        }
    }
    fun tick(time: String, day: String) {
        clock.text = time
        date.text = day
        stats.read()
    }
    fun refresh() {
        clock.setTextColor(Ui.colors(a).text)
        date.setTextColor(Ui.colors(a).text)
        stats.theme()
        val data = a.shelf.programs.take(15)
        val mark = iconMark()
        val columns = ((icons.width - icons.paddingRight) / dp(112)).coerceIn(1, 4)
        val rows = ((icons.height - icons.paddingTop - icons.paddingBottom) / dp(86)).coerceAtLeast(1)
        val paths = desktopOrder(data.size, columns, rows)
        val tiles = ProgramTiles(a, data, false, true)
        icons.numColumns = columns
        icons.adapter = object : BaseAdapter() {
            override fun getCount() = paths.size
            override fun getItem(position: Int) = data.getOrNull(paths[position])
            override fun getItemId(position: Int) = paths[position].toLong()
            override fun areAllItemsEnabled() = false
            override fun isEnabled(position: Int) = paths[position] < data.size
            override fun getView(position: Int, old: View?, parent: android.view.ViewGroup): View {
                if (!isEnabled(position)) return Space(a).apply { minimumHeight = dp(82) }
                return tiles.getView(paths[position], old, parent).apply { layoutDirection = View.LAYOUT_DIRECTION_LTR }
            }
        }
        val place = a.shelf.place
        (mark ?: place.mark?.takeIf { place.page.isEmpty() })?.restore(icons, paths.map { data.getOrNull(it)?.exe?.path.orEmpty() }, place.selected)
    }
    private fun iconMark(): ScrollMark? {
        val last = icons.firstVisiblePosition + icons.numColumns - 1
        if (last !in 0 until icons.count) return null
        return ScrollMark.capture(icons, (icons.getItemAtPosition(last) as? Program)?.exe?.path)
    }
    fun remember() { a.shelf.place.mark = iconMark() }
    fun setGuests(any: Boolean) {
        if (any != guests) {
            guests = any
            layer.animate().cancel()
            layer.visibility = View.VISIBLE
            layer.animate().alpha(if (any) 0f else 1f).setDuration(150).withEndAction {
                if (guests) layer.visibility = View.INVISIBLE
            }
            if (!any) {
                bitmap.update(paperOf)
                paperOf?.let { b -> paperSoft?.let { scene.set(b, it) } }
            }
        }
        if (any) peek()
    }
    @Volatile private var paperVersion = 0
    private var paperSoft: Bitmap? = null
    fun start() {
        if (paperOf != null) return
        val version = ++paperVersion
        val w = wide
        val h = high
        worker.execute {
            if (version != paperVersion) return@execute
            val b = Wall.make(w, h) ?: return@execute
            if (version != paperVersion) return@execute
            val blur = Scene.blur(b)
            a.runOnUiThread {
                if (version != paperVersion) return@runOnUiThread
                paperOf = b
                paperSoft = blur
                wall.picture = b
                if (!guests) { bitmap.update(b); scene.set(b, blur) }
                papered()
            }
        }
    }
    private val wallLock = Any()
    fun papered() {
        if (!a.open) return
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

    // SurfaceView không nằm trong cây ghi hình. Chỉ lấy ảnh khi cửa sổ hoặc lớp phủ đổi.
    fun peek() {
        val job = worker.job
        if (!guests || !worker.active || pending === job || !screen.holder.surface.isValid) return
        pending = job
        val image = Bitmap.createBitmap(708, maxOf(1, 708 * high / wide), Bitmap.Config.ARGB_8888)
        try {
            PixelCopy.request(screen, image, { result ->
                if (pending === job) {
                    pending = null
                    if (result == PixelCopy.SUCCESS && guests && worker.active && worker.job === job) {
                        bitmap.update(image)
                        worker.execute {
                            val blur = Scene.blur(image)
                            a.runOnUiThread {
                                if (guests && worker.active && worker.job === job) scene.set(image, blur)
                            }
                        }
                    }
                }
            }, Handler(Looper.getMainLooper()))
        } catch (_: IllegalArgumentException) { pending = null }
    }
    fun quiet() { paperVersion++; pending = null }
    fun release() {
        layer.animate().cancel()
        layer.alpha = if (guests) 0f else 1f
        layer.visibility = if (guests) View.INVISIBLE else View.VISIBLE
        icons.adapter = null
        wall.picture = null
        bitmap.update(null)
        paperOf = null
        paperSoft = null
        if (a.open) synchronized(wallLock) { Engine.deskWall(null, 0, 0) }
        scene.release()
    }
}
