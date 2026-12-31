package com.vigil.engine.ui.shell

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.text.TextPaint
import android.text.TextUtils
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.widget.FrameLayout
import com.vigil.engine.Look
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui
import kotlin.math.abs
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

internal class SnapPreview(c: Context) : View(c) {
    val box = Box()
    private val col = Ui.colors(c)
    private val radius = Ui.dp(c, Dim.WINDOW_R)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { strokeWidth = Ui.dp(c, 2) }
    init {
        elevation = Ui.dp(c, Dim.TITLE)
        visibility = INVISIBLE
    }
    override fun onDraw(canvas: Canvas) {
        paint.color = col.accent
        paint.style = Paint.Style.STROKE
        canvas.drawRoundRect(box.x, box.y, box.right, box.bottom, radius, radius, paint)
        paint.style = Paint.Style.FILL
        paint.alpha = 36
        canvas.drawRoundRect(box.x, box.y, box.right, box.bottom, radius, radius, paint)
    }
}

/** Ảnh do bên gọi sở hữu. rect tính bằng px trong cùng hệ với Dock. */
class GuestCard(val title: String, val rect: RectF, val image: Bitmap?,
                val select: () -> Unit, val close: () -> Unit, val small: Boolean = false)

internal fun WindowFrame.snapshot(limit: Int): Bitmap? {
    if (width <= 0 || height <= 0) return null
    val scale = min(1f, limit.toFloat() / max(width, height))
    return try {
        val bitmap = Bitmap.createBitmap(max(1, (width * scale).roundToInt()),
            max(1, (height * scale).roundToInt()), Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bitmap)
        canvas.scale(scale, scale)
        val radius = Ui.dp(context, Dim.WINDOW_R)
        canvas.clipPath(Path().apply {
            addRoundRect(0f, 0f, width.toFloat(), height.toFloat(), radius, radius, Path.Direction.CW)
        })
        canvas.drawColor(Ui.colors(context).window)
        draw(canvas)
        bitmap
    } catch (_: OutOfMemoryError) {
        null
    } catch (_: IllegalStateException) {
        null
    } catch (_: IllegalArgumentException) {
        // Bitmap chỉ dùng được trên GPU.
        null
    }
}

internal class Overview(
    c: Context, cards: List<GuestCard>, private val bounds: () -> Box,
    private val finish: (Overview) -> Unit
) : FrameLayout(c) {
    private val col = Ui.colors(c)
    private val gap = Ui.dp(c, Dim.LIGHT_GAP)
    private val caption = Ui.dp(c, Type.SECTION + Dim.LIGHT_GAP)
    private val hit = Ui.dp(c, Dim.HIT)
    private val slop = ViewConfiguration.get(c).scaledTouchSlop
    private val calm = Ui.calm(c)
    private var closing = false
    private var selected = 0
    private var page = 0
    private var capacity = cards.size
    private val tiles: ArrayList<Tile> = cards.mapTo(ArrayList()) { Tile(c, it) }
    private lateinit var grid: WindowGrid
    private val fade = Paint().apply { color = col.scrim }
    private val strength = fade.alpha
    private val motion = Motion(this, Springs.OVERVIEW) { present(it) }.apply { opacityOnly = true }

    init {
        clipChildren = false
        isFocusableInTouchMode = true
        accessibilityPaneTitle = Look.t("Mọi cửa sổ", "All windows")
        setOnClickListener { dismiss() }
        for (tile in tiles) addView(tile)
    }

    private fun present(t: Float) {
        val progress = t.coerceIn(0f, 1f)
        fade.alpha = (strength * progress).toInt()
        invalidate()
        for (i in tiles.indices) tiles[i].place(progress)
    }

    override fun dispatchDraw(canvas: Canvas) {
        canvas.drawRect(0f, bounds().y, width.toFloat(), height.toFloat(), fade)
        super.dispatchDraw(canvas)
    }

    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        val first = !::grid.isInitialized
        val area = bounds()
        capacity = max(1, (area.w / (hit * 3)).toInt()) * max(1, (area.h / (hit * 2)).toInt())
        page = selected / capacity
        val start = page * capacity
        grid = WindowGrid(min(tiles.size - start, capacity), area, gap, caption)
        for (i in tiles.indices) {
            val tile = tiles[i]
            val box = grid.cells.getOrNull(i - start)
            tile.visibility = if (box == null) INVISIBLE else VISIBLE
            if (box == null) continue
            tile.layout(box.x.roundToInt(), box.y.roundToInt(), box.right.roundToInt(), box.bottom.roundToInt())
            tile.prepare()
            tile.place(motion.value)
        }
        if (first && !closing) {
            if (!isInTouchMode) tiles.firstOrNull()?.requestFocus()
            motion.to(1f)
        }
    }

    fun dismiss(action: (() -> Unit)? = null) {
        if (closing) return
        closing = true
        motion.to(0f) {
            finish(this)
            action?.invoke()
        }
    }

    override fun dispatchKeyEvent(event: KeyEvent) = handle(event) || super.dispatchKeyEvent(event)

    fun handle(event: KeyEvent): Boolean {
        if (closing || !::grid.isInitialized) return true
        if (event.action != KeyEvent.ACTION_DOWN) return false
        val local = selected % capacity
        val next = when (event.keyCode) {
            KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BACK -> { dismiss(); return true }
            KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER -> {
                tiles[selected].performClick()
                return true
            }
            KeyEvent.KEYCODE_TAB -> (selected + if (event.isShiftPressed) -1 else 1).mod(tiles.size)
            KeyEvent.KEYCODE_DPAD_LEFT -> selected - 1
            KeyEvent.KEYCODE_DPAD_RIGHT -> selected + 1
            KeyEvent.KEYCODE_DPAD_UP -> page * capacity + grid.move(local, 0, -1)
            KeyEvent.KEYCODE_DPAD_DOWN -> page * capacity + grid.move(local, 0, 1)
            else -> return false
        }
        focus(next)
        return true
    }

    private fun focus(index: Int) {
        selected = index.coerceIn(0, tiles.lastIndex)
        if (selected / capacity != page) {
            tiles[selected].visibility = VISIBLE
            requestLayout()
        }
        tiles[selected].requestFocus()
    }

    private inner class Tile(c: Context, val card: GuestCard) : View(c) {
        private val ink = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
        private val label = TextPaint(Paint.ANTI_ALIAS_FLAG).apply {
            typeface = Ui.face(c, 600)
            textSize = Ui.dp(c, Type.SECTION) * resources.configuration.fontScale
            textAlign = Paint.Align.CENTER
            color = col.onAccent
            setShadowLayer(gap / 2, 0f, gap / 4, col.scrim)
        }
        private var name = card.title
        private val image = RectF()
        private val dest = RectF()
        private val radius = Ui.dp(c, Dim.MENU_R)
        private val stroke = Ui.dp(c, 2)
        private var down = 0f
        private var across = 0f
        private var swiped = false
        private var removing = false
        private val swipe = Motion(this, Springs.MOVE) { translationY = it }
        init {
            contentDescription = card.title
            isFocusable = true
            setOnClickListener { if (!removing) dismiss(card.select) }
            setOnFocusChangeListener { _, has ->
                if (has) selected = tiles.indexOf(this).coerceAtLeast(0)
            }
        }

        fun prepare() {
            val bmp = card.image
            val aspect = if (bmp != null) bmp.width.toFloat() / bmp.height
                else max(1f, card.rect.width()) / max(1f, card.rect.height())
            val h = min(max(1f, height - caption), width / aspect)
            val w = h * aspect
            val x = (width - w) / 2
            val y = (height - caption - h) / 2
            dest.set(x, y, x + w, y + h)
            name = TextUtils.ellipsize(card.title, label, width.toFloat(), TextUtils.TruncateAt.END).toString()
        }

        fun place(t: Float) {
            if (visibility != VISIBLE) return
            val src = card.rect
            val k = if (calm) 1f else t
            val a = 1f - k
            image.set(dest.left * k + (src.left - left) * a, dest.top * k + (src.top - top) * a,
                dest.right * k + (src.right - left) * a, dest.bottom * k + (src.bottom - top) * a)
            label.alpha = (255 * t).toInt()
            // Cửa sổ đang thu nhỏ: hiện ra trước khi chạm mép Dock, không chui từ phía sau.
            ink.alpha = if (card.small) (255 * ((k - .35f) / .4f).coerceIn(0f, 1f)).toInt() else 255
            if (calm && !removing) alpha = t
            invalidate()
        }

        override fun onDraw(canvas: Canvas) {
            ink.style = Paint.Style.FILL
            val bitmap = card.image
            if (bitmap != null && !bitmap.isRecycled) canvas.drawBitmap(bitmap, null, image, ink)
            else {
                ink.color = col.window
                canvas.drawRoundRect(image, radius, radius, ink)
            }
            if (isFocused || isHovered || isPressed) {
                ink.style = Paint.Style.STROKE
                ink.strokeWidth = stroke
                ink.color = col.accent
                canvas.drawRoundRect(image, radius, radius, ink)
            }
            canvas.drawText(name, image.centerX(), image.bottom + caption * .75f, label)
        }

        override fun drawableStateChanged() {
            super.drawableStateChanged()
            invalidate()
        }

        override fun onTouchEvent(event: MotionEvent): Boolean {
            if (closing || removing) return true
            val dy = event.rawY - down
            val dx = event.rawX - across
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    isPressed = true
                    swipe.snap(0f)
                    down = event.rawY
                    across = event.rawX
                    swiped = false
                }
                MotionEvent.ACTION_MOVE -> {
                    if (abs(dy) > slop || abs(dx) > slop) {
                        isPressed = false
                        swiped = true
                        if (!calm) translationY = min(0f, dy)
                    }
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    isPressed = false
                    when {
                        event.actionMasked == MotionEvent.ACTION_CANCEL -> resetSwipe()
                        dy < -hit && abs(dy) > abs(dx) -> removeTile()
                        abs(dx) > hit -> {
                            focus(selected + if (dx < 0) capacity else -capacity)
                            resetSwipe()
                        }
                        !swiped -> performClick()
                        else -> resetSwipe()
                    }
                }
            }
            return true
        }

        private fun resetSwipe() {
            swipe.snap(translationY)
            swipe.to(0f)
        }

        private fun removeTile() {
            removing = true
            swipe.snap(translationY)
            swipe.to(-bottom.toFloat()) {
                tiles.remove(this)
                removeView(this)
                card.close()
                if (tiles.isEmpty()) dismiss()
                else {
                    selected = min(selected, tiles.lastIndex)
                    requestLayout()
                }
            }
        }
    }
}
