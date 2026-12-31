package com.vigil.engine.ui.shell

import com.vigil.engine.*
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.RectF
import android.view.MotionEvent
import android.view.ViewGroup
import com.vigil.engine.Look.t
import android.view.Gravity
import android.view.View
import android.widget.*
import com.vigil.engine.ui.glass.*
import com.vigil.engine.ui.theme.*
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
    private var guestRects = emptyList<RectF>()
    private val layer = object : FrameLayout(a) {
        // SurfaceView nằm dưới lớp nền. Chừa phần của Windows cả khi kéo, kể cả ô chưa mờ.
        override fun drawChild(canvas: Canvas, child: View, drawingTime: Long): Boolean {
            if (guestRects.isEmpty()) return super.drawChild(canvas, child, drawingTime)
            val save = canvas.save()
            if (child === wall) canvas.clipOutRect(screen.left, screen.top, screen.right, screen.bottom)
            else for (rect in guestRects) canvas.clipOutRect(rect)
            val result = super.drawChild(canvas, child, drawingTime)
            canvas.restoreToCount(save)
            return result
        }

        override fun dispatchTouchEvent(e: MotionEvent): Boolean {
            if (e.actionMasked == MotionEvent.ACTION_DOWN && guestRects.any { it.contains(e.x, e.y) }) return false
            return super.dispatchTouchEvent(e)
        }
    }
    private val icons = DesktopIcons(a)
    private val bitmap = BitmapBackdrop(root)
    private val widgets = WidgetShelf(a, bitmap, icons)
    private var windows = emptyList<DesktopWindow>()
    private val faded = java.util.WeakHashMap<View, Boolean>()
    private val updateCoverage = Runnable {
        cover(widgets.view)
        cover(icons)
    }
    val behind = StackBackdrop(bitmap)
    private var paperOf: Bitmap? = null
    private var guests = false
    private var pending: Core.Job? = null
    private fun dp(n: Number) = Ui.px(a, n)
    init {
        layer.clipChildren = false
        layer.clipToPadding = false
        root.addView(layer, -1, -1)
        layer.addView(wall, -1, -1)
        val anchor = View(a)
        layer.addView(anchor, 1, 1)
        wall.setOnTouchListener { _, e ->
            if (e.actionMasked == MotionEvent.ACTION_DOWN) {
                anchor.translationX = e.x
                anchor.translationY = e.y
            }
            false
        }
        wall.setOnLongClickListener { a.apps.popup(anchor, widgetItems()); true }
        wall.setOnContextClickListener { a.apps.popup(anchor, widgetItems()); true }
        widgets.view.onSafeArea = { a.apps.insets(it) }
        widgets.view.clipToPadding = false
        layer.addView(widgets.view, -1, -1)
        widgets.view.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> scheduleCoverage() }
        icons.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> scheduleCoverage() }
        layer.addView(icons, LayoutParams(-2, -1, Gravity.RIGHT))
    }

    fun insets(safe: SafeArea, dock: Int) {
        widgets.dockHeight = dock
        val lp = icons.layoutParams as LayoutParams
        val right = safe.iconRight(dp(Dim.HIT / 4))
        val bottom = maxOf(safe.windowBottom, safe.dockBottom + dock + dp(Dim.LIGHT_GAP))
        if (lp.leftMargin == safe.left && lp.rightMargin == right &&
            lp.topMargin == safe.windowTop && lp.bottomMargin == bottom) return
        lp.setMargins(safe.left, safe.windowTop, right, bottom)
        icons.layoutParams = lp
    }

    fun iconFor(key: String) = icons.imageFor(key)
    fun widgetItems() = widgets.view.items() + MenuItem(t("Sắp xếp lại", "Clean up")) { icons.reset() }

    fun guestBounds(rects: List<RectF>) {
        if (guestRects == rects) return
        guestRects = rects
        layer.invalidate()
    }

    fun windowsChanged(value: List<DesktopWindow>) {
        if (windows == value) return
        windows = value
        scheduleCoverage()
    }

    private fun scheduleCoverage() {
        layer.removeCallbacks(updateCoverage)
        layer.post(updateCoverage)
    }

    private fun cover(group: ViewGroup) {
        for (i in 0 until group.childCount) {
            val tile = group.getChildAt(i)
            if (tile.visibility == View.GONE) continue
            val box = Box((group.left + tile.left).toFloat(), (group.top + tile.top).toFloat(),
                tile.width.toFloat(), tile.height.toFloat())
            val hide = box.coveredBy(windows)
            // ProgramTiles có thể gắn lại các bộ nghe trên ô đang bị che.
            if (hide == faded.containsKey(tile) && tile.isFocusable != hide) continue
            tile.isEnabled = !hide
            tile.isFocusable = !hide
            tile.isClickable = !hide
            tile.isLongClickable = !hide
            if (hide == faded.containsKey(tile)) continue
            if (hide) faded[tile] = true else faded.remove(tile)
            tile.importantForAccessibility = if (hide) View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS
                else View.IMPORTANT_FOR_ACCESSIBILITY_AUTO
            tile.animate().cancel()
            tile.animate().alpha(if (hide) 0f else 1f).setDuration(150).start()
        }
    }

    fun refresh() {
        icons.refresh()
        widgets.refresh()
        scheduleCoverage()
    }

    fun setGuests(any: Boolean) {
        if (any != guests) {
            guests = any
            layer.invalidate()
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
    fun quiet() { icons.cancel(); paperVersion++; pending = null }
    fun release() {
        layer.removeCallbacks(updateCoverage)
        icons.release()
        wall.picture = null
        bitmap.update(null)
        paperOf = null
        paperSoft = null
        if (a.open) synchronized(wallLock) { Engine.deskWall(null, 0, 0) }
        scene.release()
    }
}
