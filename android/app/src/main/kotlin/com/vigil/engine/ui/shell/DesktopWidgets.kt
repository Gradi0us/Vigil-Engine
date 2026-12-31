package com.vigil.engine.ui.shell

import android.content.SharedPreferences
import android.text.TextUtils
import android.view.*
import android.widget.*
import com.vigil.engine.*
import com.vigil.engine.ui.apps.displayTitle
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.motion.Spring
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.*
import kotlin.math.ceil

internal class DesktopIcons(private val a: DesktopActivity) : ViewGroup(a),
    SharedPreferences.OnSharedPreferenceChangeListener, Choreographer.FrameCallback {
    private val prefs = Store.prefs(a)
    private val art = IconArt(a)
    private val clock = Choreographer.getInstance()
    private val press = IconPress(ViewConfiguration.get(a).scaledTouchSlop)
    private val velocity = VelocityTracker.obtain()
    private var keys = emptyList<String>()
    private var saved = emptySet<String>()
    private var scale = Ui.iconScale(a)
    private lateinit var slots: IconSlots
    private val grid get() = slots.grid
    private val dock get() = a.apps.dock
    private var selected = -1
    private var target = -1
    private var downX = 0f
    private var downY = 0f
    private var last = 0L
    private var calm = false
    private var pending = false

    init {
        clipChildren = false
        clipToPadding = false
        layoutDirection = LAYOUT_DIRECTION_LTR
    }

    private inner class Tile(val game: Program) : LinearLayout(a) {
        val image = ImageView(a)
        private val title = label(a, Type.SECTION, 600, Ui.colors(a).onAccent)
        val dx = Spring(Springs.DOCK.response, 1f)
        val dy = Spring(Springs.DOCK.response, 1f)
        init {
            orientation = VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            title.text = game.displayTitle
            title.gravity = Gravity.CENTER
            title.ellipsize = TextUtils.TruncateAt.END
            title.maxLines = 2
            title.setShadowLayer(px(3).toFloat(), 0f, 1f, Ui.colors(a).scrim)
            addView(image, 1, 1)
            addView(title, -1, -2)
            interactive(title.text)
            setOnClickListener { a.run(game, origin = image.iconBounds(a.apps.root)) }
            setOnLongClickListener { a.apps.popup(it, a.apps.programMenu(game)); true }
        }

        fun bind() {
            val pad = px(Dim.SPACE)
            background = if (game.exe.path == a.shelf.place.selected) rounded(Ui.colors(a).select) else null
            setPadding(pad, pad, pad, 0)
            title.textSize = Type.SECTION
            val wraps = title.paint.measureText(title.text, 0, title.length()) > px(88 + 53 * (scale - 1)) - 2 * pad
            if (wraps) title.textSize = Type.NOTE
            title.includeFontPadding = !wraps
            title.setPadding(0, if (wraps) pad / 2 else pad, 0, 0)
            val side = px(53f * scale)
            image.layoutParams = LayoutParams(side, side)
            art.bind(image, game, ceil(side * 1.08f).toInt())
        }

        fun shift(x: Float, y: Float) {
            if (calm) {
                dx.snap(x)
                dy.snap(y)
                translationX = x
                translationY = y
            } else {
                dx.to(x)
                dy.to(y)
                if (dx.running || dy.running) schedule()
            }
        }
    }

    private fun tile(i: Int) = getChildAt(i) as Tile
    fun imageFor(key: String): ImageView? {
        val i = keys.indexOf(key)
        return if (i >= 0 && tile(i).visibility == VISIBLE) tile(i).image else null
    }

    fun refresh() {
        if (selected >= 0) { pending = true; return }
        pending = false
        scale = Ui.iconScale(a)
        calm = Ui.calm(a)
        saved = prefs.getStringSet(Ui.ICON_POSITIONS, null).orEmpty()
        val games = a.shelf.programs.take(15)
        keys = games.map { it.exe.path }
        if (childCount > games.size) removeViews(games.size, childCount - games.size)
        for (i in games.indices) {
            if (i == childCount) addView(Tile(games[i]))
            else if (tile(i).game !== games[i]) {
                removeViewAt(i)
                addView(Tile(games[i]), i)
            }
            tile(i).bind()
        }
        visibility = if (games.isEmpty()) GONE else VISIBLE
        requestLayout()
    }

    fun reset() {
        saved = emptySet()
        prefs.edit().remove(Ui.ICON_POSITIONS).apply()
        requestLayout()
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        prefs.registerOnSharedPreferenceChangeListener(this)
        refresh()
    }

    override fun onSharedPreferenceChanged(p: SharedPreferences, key: String?) {
        if (key == Ui.ICON_SCALE || key == Ui.CALM || key == null) refresh()
    }

    override fun onDetachedFromWindow() {
        prefs.unregisterOnSharedPreferenceChangeListener(this)
        cancel()
        super.onDetachedFromWindow()
    }

    override fun onMeasure(w: Int, h: Int) {
        val height = MeasureSpec.getSize(h)
        val next = DesktopGrid(childCount, MeasureSpec.getSize(w), height, resources.displayMetrics.density, scale)
        slots = IconSlots(next, keys, saved)
        for (i in 0 until childCount) {
            val tile = tile(i)
            tile.visibility = if (i < next.size) VISIBLE else GONE
            if (i < next.size) tile.measure(
                MeasureSpec.makeMeasureSpec(next.cellWidth, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(next.cellHeight, MeasureSpec.EXACTLY)
            )
        }
        setMeasuredDimension(next.width, height)
    }

    private var landing: Tile? = null
    private var previousLeft = 0
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        for (i in 0 until grid.size) {
            val x = grid.x(slots.home[i])
            val y = grid.y(slots.home[i])
            val tile = tile(i)
            if (tile !== landing && tile.isLaidOut && tile.width == grid.cellWidth && selected < 0) {
                val dx = previousLeft + tile.left - l - x
                val dy = tile.top - y
                if (dx != 0 || dy != 0) {
                    tile.dx.snap(tile.translationX + dx)
                    tile.dy.snap(tile.translationY + dy)
                    tile.translationX = tile.dx.value
                    tile.translationY = tile.dy.value
                    tile.shift(0f, 0f)
                }
            }
            tile.layout(x, y, x + grid.cellWidth, y + grid.cellHeight)
        }
        landing = null
        previousLeft = l
    }

    private fun preview(slot: Int) {
        if (target == slot) return
        target = slot
        slots.move(selected, slot)
        for (i in 0 until grid.size) if (i != selected) {
            val tile = tile(i)
            tile.shift((grid.x(slots.preview[i]) - tile.left).toFloat(), (grid.y(slots.preview[i]) - tile.top).toFloat())
        }
    }

    private fun schedule() {
        if (last != 0L) return
        last = System.nanoTime()
        clock.postFrameCallback(this)
    }

    override fun doFrame(frameTimeNanos: Long) {
        val dt = (frameTimeNanos - last).coerceAtLeast(0L) * 1e-9
        var running = false
        for (i in 0 until childCount) {
            val tile = tile(i)
            tile.dx.advance(dt)
            tile.dy.advance(dt)
            tile.translationX = tile.dx.value
            tile.translationY = tile.dy.value
            if (tile.dx.running || tile.dy.running) running = true
        }
        last = if (running) frameTimeNanos else 0L
        if (running) clock.postFrameCallback(this)
    }

    override fun dispatchTouchEvent(e: MotionEvent): Boolean {
        val x = left + e.x
        val y = top + e.y
        if (e.actionMasked == MotionEvent.ACTION_DOWN) {
            val slot = grid.hit(width - e.x, e.y)
            val i = slots.home.indexOf(slot)
            if (i < 0 || !tile(i).isEnabled || dock.drop.active) return false
            selected = i
            target = -1
            downX = x
            downY = y
            velocity.clear()
            press.down(x, y, e.eventTime, e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE)
            tile(i).isPressed = true
        }
        if (selected < 0) return false
        val current = tile(selected)
        velocity.addMovement(e)
        val cancel = e.actionMasked == MotionEvent.ACTION_CANCEL || e.actionMasked == MotionEvent.ACTION_POINTER_DOWN
        if (!cancel) {
            for (i in 0 until e.historySize)
                press.track(left + e.getHistoricalX(i), top + e.getHistoricalY(i), e.getHistoricalEventTime(i))
            press.track(x, y, e.eventTime)
            if (press.moved) current.isPressed = false
            if (press.dragging) {
                if (!dock.drop.active) dock.drop.start(current.image, null, current.game, downX, downY)
                dock.drop.move(x, y)
                preview(if (dock.drop.inDock) -1 else grid.hit(width - e.x, e.y))
            }
        }
        if (cancel || e.actionMasked == MotionEvent.ACTION_UP) {
            current.isPressed = false
            if (dock.drop.active) {
                if (!cancel && target >= 0 && selected < grid.size) {
                    slots.move(selected, target)
                    landing = current
                    saved = slots.save(keys, saved)
                    prefs.edit().putStringSet(Ui.ICON_POSITIONS, saved).apply()
                    requestLayout()
                } else preview(-1)
                dock.drop.finish(!cancel, velocity)
            } else if (!cancel && !press.moved) {
                if (press.menu(e.eventTime)) current.performLongClick() else current.performClick()
            }
            selected = -1
            velocity.clear()
            if (pending) refresh()
        }
        return true
    }

    fun release() {
        cancel()
        keys = emptyList()
        saved = emptySet()
        art.clear()
        removeAllViews()
    }

    fun cancel() {
        if (selected >= 0) {
            tile(selected).isPressed = false
            selected = -1
            dock.drop.stop()
        }
        velocity.clear()
        landing = null
        clock.removeFrameCallback(this)
        last = 0L
        for (i in 0 until childCount) {
            val tile = tile(i)
            tile.dx.snap(0f)
            tile.dy.snap(0f)
            tile.translationX = 0f
            tile.translationY = 0f
        }
    }
}
