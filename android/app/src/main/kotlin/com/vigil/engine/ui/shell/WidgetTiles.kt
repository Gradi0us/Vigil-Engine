package com.vigil.engine.ui.shell

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapShader
import android.graphics.Canvas
import android.graphics.ComposeShader
import android.graphics.LinearGradient
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PorterDuff
import android.graphics.Shader
import android.text.TextPaint
import android.text.TextUtils
import com.vigil.engine.Look.t
import com.vigil.engine.ui.glass.Backdrop
import com.vigil.engine.ui.glass.AdaptiveInk
import com.vigil.engine.ui.glass.GlassSamples
import com.vigil.engine.ui.glass.GlassPane
import com.vigil.engine.ui.glass.GlassStyle
import com.vigil.engine.ui.kit.Icon
import com.vigil.engine.ui.kit.buttonRole
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.shell.WidgetLayout.Companion.PAD
import com.vigil.engine.ui.shell.WidgetLayout.Companion.SIDE
import com.vigil.engine.ui.shell.WidgetLayout.Companion.WIDE
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui

internal abstract class WidgetTile(c: Context, behind: Backdrop, val kind: WidgetKind) :
    GlassPane(c, GlassStyle.PANEL, behind) {
    protected var palette = Ui.colors(c)
        private set
    protected val pen = Paint(Paint.ANTI_ALIAS_FLAG).apply { strokeCap = Paint.Cap.ROUND }
    private var ink = AdaptiveInk.choose(intArrayOf(palette.window))
    protected val textColor get() = ink.foreground
    protected var accent = textColor
        private set
    protected var secondary = textColor
        private set
    protected val ring = IntArray(3)
    private fun colors() {
        accent = ink.readable(palette.accent)
        secondary = ink.readable(palette.text2)
        ring[0] = ink.readable(palette.green)
        ring[1] = accent
        ring[2] = ink.readable(palette.yellow)
    }
    protected fun font(size: Float, weight: Int, center: Boolean = true) = TextPaint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Ui.face(context, weight)
        textSize = size
        textAlign = if (center) Paint.Align.CENTER else Paint.Align.LEFT
    }

    private val curve = Path()
    private val border = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE }
    private var sx = 1f
    private var sy = 1f
    private var calm = false
    private val spring = Motion(this, Springs.KNOB) {
        val k = it.coerceIn(0f, 1f)
        press = k
        scaleX = if (calm) 1f else 1f - .03f * k
        scaleY = scaleX
        alpha = if (calm) 1f - .15f * k else 1f
    }.apply { opacityOnly = true }

    init {
        samples = GlassSamples(behind, 20, 10) {
            val start = if (kind == WidgetKind.GAME) 7 else 2
            ink = AdaptiveInk.choose(it.region(start, 19, 1, 9), target = 5.5)
            colors()
            invalidate()
        }
        isClickable = true
        isFocusable = true
        defaultFocusHighlightEnabled = false
        buttonRole()
    }

    override fun setPressed(pressed: Boolean) {
        if (pressed == isPressed) return
        super.setPressed(pressed)
        calm = Ui.calm(context)
        spring.to(if (pressed) 1f else 0f)
        invalidate()
    }

    override fun drawableStateChanged() {
        super.drawableStateChanged()
        invalidate()
    }

    override fun onDetachedFromWindow() {
        spring.snap(0f)
        super.onDetachedFromWindow()
    }

    fun restyle() {
        palette = Ui.colors(context)
        colors()
        onSharedPreferenceChanged(com.vigil.engine.Store.prefs(context), null)
        invalidate()
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        sx = w / if (kind == WidgetKind.GAME) WIDE else SIDE
        sy = h / SIDE
        radius = Dim.DOCK_R * sy
        // Kéo tiếp tuyến vào cạnh thẳng để góc chuyển mềm hơn cung tròn.
        val a = radius * 1.4f
        val b = radius * .52f
        curve.rewind()
        curve.moveTo(a, 0f)
        curve.lineTo(w - a, 0f)
        curve.cubicTo(w - b, 0f, w.toFloat(), b, w.toFloat(), a)
        curve.lineTo(w.toFloat(), h - a)
        curve.cubicTo(w.toFloat(), h - b, w - b, h.toFloat(), w - a, h.toFloat())
        curve.lineTo(a, h.toFloat())
        curve.cubicTo(b, h.toFloat(), 0f, h - b, 0f, h - a)
        curve.lineTo(0f, a)
        curve.cubicTo(0f, b, b, 0f, a, 0f)
        curve.close()
    }

    final override fun onDraw(canvas: Canvas) {
        val save = canvas.save()
        canvas.clipPath(curve)
        super.onDraw(canvas)
        canvas.drawColor(ink.overlay)
        canvas.scale(sx, sy)
        drawContent(canvas)
        canvas.restoreToCount(save)
        val focus = isFocused && !isInTouchMode
        if (isHovered || isPressed || !isEnabled) {
            border.style = Paint.Style.FILL
            border.color = when {
                !isEnabled -> palette.scrim
                isPressed -> palette.press
                else -> palette.hover
            }
            canvas.drawPath(curve, border)
        }
        border.style = Paint.Style.STROKE
        border.color = if (focus) palette.accent else palette.edge
        border.strokeWidth = if (focus) sy * 4 else sy
        canvas.drawPath(curve, border)
    }

    abstract fun bind(data: WidgetData)
    protected abstract fun drawContent(canvas: Canvas)
}

internal class ClockTile(c: Context, behind: Backdrop) : WidgetTile(c, behind, WidgetKind.CLOCK) {
    private val weekday = font(Type.NOTE, 750)
    private val numeral = font(Type.TITLE * 2.2f, 300)
    private val month = font(Type.NOTE, 500)
    private val hour = font(Type.HEAD, 650)
    private var day = ""
    private var number = ""
    private var label = ""
    private var time = ""

    override fun bind(data: WidgetData) {
        val now = data.now
        val next = WidgetText.clock(now)
        val name = WidgetText.day(now)
        val m = WidgetText.month(now)
        val n = now.dayOfMonth.toString()
        if (next == time && day == name && label == m && number == n) return
        time = next
        day = name
        number = n
        label = m
        contentDescription = t("$day, $number $label, $time", "$day, $label $number, $time")
        invalidate()
    }

    override fun drawContent(canvas: Canvas) {
        weekday.color = accent
        numeral.color = textColor
        month.color = secondary
        hour.color = textColor
        val x = SIDE / 2
        canvas.drawText(day, x, PAD + 10, weekday)
        canvas.drawText(number, x, 63f, numeral)
        canvas.drawText(label, x, 79f, month)
        canvas.drawText(time, x, SIDE - PAD - 1, hour)
    }
}

internal class MachineTile(c: Context, behind: Backdrop) : WidgetTile(c, behind, WidgetKind.MACHINE) {
    private val icons = arrayOf(Icon.BATTERY, Icon.MEMORY, Icon.DISK)
    private val values = IntArray(3) { -2 }
    private val labels = Array(3) { "" }
    private val digits = font(Type.NOTE, 600)

    override fun bind(data: WidgetData) {
        var changed = false
        for (i in values.indices) {
            val v = when (i) {
                0 -> data.battery
                1 -> data.ramUsed
                else -> data.driveUsed
            }?.takeIf { it in 0..100 } ?: -1
            if (values[i] != v) {
                values[i] = v
                labels[i] = if (v < 0) t("—", "—") else t("$v%", "$v%")
                changed = true
            }
        }
        contentDescription = t("Máy, pin ${labels[0]}, RAM đã dùng ${labels[1]}, ổ C đã dùng ${labels[2]}",
            "Computer, battery ${labels[0]}, RAM used ${labels[1]}, drive C used ${labels[2]}")
        if (changed) invalidate()
    }

    override fun drawContent(canvas: Canvas) {
        val x = SIDE / 2
        digits.color = textColor
        pen.style = Paint.Style.STROKE
        pen.strokeWidth = 3.5f
        for (i in values.indices) {
            val color = ring[i]
            val r = x - PAD - pen.strokeWidth / 2 - i * 5f
            pen.color = color
            pen.alpha = 50
            canvas.drawCircle(x, x, r, pen)
            pen.alpha = 255
            if (values[i] > 0) canvas.drawArc(x-r, x-r, x+r, x+r, -90f, values[i] * 3.6f, false, pen)
            val y = x + (i - 1) * Type.BODY
            icons[i].draw(canvas, x - 16, y, Type.BODY, color, values[i].coerceAtLeast(0) / 100f)
            canvas.drawText(labels[i], x + 7, y + 4, digits)
        }
    }
}

internal class GameTile(c: Context, behind: Backdrop) : WidgetTile(c, behind, WidgetKind.GAME) {
    private val heading = font(Type.NOTE, 700, false)
    private val title = font(Type.HEAD, 650, false)
    private val note = font(Type.NOTE, 500, false)
    private val image = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
    private val iconRect = android.graphics.RectF().apply {
        val x = (SIDE - PAD - Dim.LIGHT_GAP) / 2
        val r = Dim.DOCK_ICON / 2
        set(x - r, SIDE / 2 - r, x + r, SIDE / 2 + r)
    }
    private var icon: Bitmap? = null
    private var cover: Bitmap? = null
    private var hasGame = false
    private var name = ""
    private var caption = ""
    private var detail = ""
    private val coverWidth = SIDE - PAD
    private val start = coverWidth - Dim.LIGHT_GAP

    fun clearCover() {
        icon = null
        image.shader = null
        cover = null
    }

    private fun setCover(bitmap: Bitmap?) {
        clearCover()
        if (bitmap == null) return
        cover = bitmap
        val scale = maxOf(coverWidth / bitmap.width, SIDE / bitmap.height)
        val source = BitmapShader(bitmap, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP)
        source.setLocalMatrix(Matrix().apply {
            setScale(scale, scale)
            postTranslate((coverWidth - bitmap.width * scale) / 2, (SIDE - bitmap.height * scale) / 2)
        })
        val fade = LinearGradient(coverWidth * .42f, 0f, start, 0f, palette.glass,
            0, Shader.TileMode.CLAMP)
        image.shader = ComposeShader(source, fade, PorterDuff.Mode.DST_IN)
    }

    override fun bind(data: WidgetData) {
        val game = data.game
        val art = game?.cover?.takeUnless { it.isRecycled }
        val label = if (game == null) t("Kho game", "Game library") else t("Chơi tiếp", "Continue playing")
        val full = game?.title ?: t("Thêm game", "Add a game")
        val last = WidgetText.played(game?.lastPlayed, data.now)
        val description = if (game == null) full else t("Chơi $full", "Play $full") + if (last.isEmpty()) "" else ", $last"
        if (description == contentDescription && label == caption && cover === art && icon === game?.icon) return
        contentDescription = description
        hasGame = game != null
        caption = label
        name = TextUtils.ellipsize(full, title, WIDE - start - PAD, TextUtils.TruncateAt.END).toString()
        detail = last
        if (cover !== art) setCover(art)
        icon = game?.icon
        invalidate()
    }

    override fun drawContent(canvas: Canvas) {
        if (cover?.isRecycled == false) canvas.drawRect(0f, 0f, coverWidth, SIDE, image)
        else if (icon?.isRecycled == false) canvas.drawBitmap(requireNotNull(icon), null, iconRect, image)
        else if (!hasGame) Icon.GAMEPAD.draw(canvas, start / 2, SIDE / 2, Dim.DOCK_ICON, accent)
        heading.color = accent
        title.color = textColor
        note.color = secondary
        canvas.drawText(caption, start, 26f, heading)
        canvas.drawText(name, start, if (detail.isEmpty()) 56f else 49f, title)
        if (detail.isNotEmpty()) canvas.drawText(detail, start, 66f, note)
        val r = Dim.WINDOW_R
        val x = WIDE - PAD - r
        val y = SIDE - PAD - r
        pen.style = Paint.Style.FILL
        pen.color = palette.accent
        canvas.drawCircle(x, y, r, pen)
        val symbol = if (hasGame) Icon.PLAY else Icon.PLUS
        symbol.draw(canvas, x, y, Type.TITLE, palette.onAccent)
    }
}
