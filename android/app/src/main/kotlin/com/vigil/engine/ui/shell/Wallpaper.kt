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
    private val stats = Rings(a)
    private val icons = GridView(a)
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
            gravity = Gravity.CENTER
            addView(date)
            addView(clock)
        }
        fun widget(top: Int, height: Int, child: View) {
            val pane = GlassPane(a, GlassStyle.PANEL, bitmap)
            pane.addView(child, -1, -1)
            layer.addView(pane, LayoutParams(dp(220), dp(height)).apply {
                leftMargin = dp(28)
                topMargin = dp(top)
            })
        }
        widget(52, 106, info)
        widget(170, 92, stats)
        icons.apply {
            numColumns = GridView.AUTO_FIT
            columnWidth = dp(92)
            verticalSpacing = dp(6)
            setPadding(0, dp(44), dp(16), dp(80))
            selector = android.graphics.drawable.ColorDrawable()
        }
        layer.addView(icons, LayoutParams(dp(476), -1, Gravity.END))
    }
    fun tick(time: String, day: String) {
        clock.text = time
        date.text = day
        stats.read(a)
    }
    fun refresh() {
        clock.setTextColor(Ui.colors(a).text)
        date.setTextColor(Ui.colors(a).text)
        val data = a.shelf.programs.take(15)
        val mark = ScrollMark.capture(icons, (icons.getItemAtPosition(icons.firstVisiblePosition) as? Program)?.exe?.path)
        icons.adapter = ProgramTiles(a, data, false, true)
        val place = a.shelf.place
        (mark ?: place.mark?.takeIf { place.page.isEmpty() })?.restore(icons, data.map { it.exe.path }, place.selected)
    }
    fun remember() {
        a.shelf.place.mark = ScrollMark.capture(icons, (icons.getItemAtPosition(icons.firstVisiblePosition) as? Program)?.exe?.path)
    }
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
