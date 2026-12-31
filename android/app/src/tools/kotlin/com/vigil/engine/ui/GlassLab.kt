package com.vigil.engine.ui

import android.app.Activity
import android.content.res.ColorStateList
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.StateListDrawable
import android.os.Bundle
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.TextView
import com.vigil.engine.Look
import com.vigil.engine.ui.glass.BackdropSource
import com.vigil.engine.ui.glass.FrameWatch
import com.vigil.engine.ui.glass.GlassPane
import com.vigil.engine.ui.glass.GlassStyle
import com.vigil.engine.ui.glass.GlassTier
import com.vigil.engine.ui.motion.DragTracker
import com.vigil.engine.ui.motion.Genie
import com.vigil.engine.ui.motion.Motion
import com.vigil.engine.ui.motion.SpringSpec
import com.vigil.engine.ui.motion.Springs
import com.vigil.engine.ui.theme.Accent
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Type
import com.vigil.engine.ui.theme.Ui
import kotlin.math.abs

class GlassLab : Activity() {
    private val palette by lazy { Ui.colors(this) }
    private fun px(dp: Float) = Ui.px(this, dp)
    private val pad by lazy { px(Dim.ROW_PAD) }
    private lateinit var root: FrameLayout
    private lateinit var stage: FrameLayout
    private lateinit var card: GlassPane
    private lateinit var toolbar: GlassPane
    private lateinit var dock: GlassPane
    private lateinit var destination: View
    private lateinit var genie: Genie
    private lateinit var title: TextView
    private lateinit var xMotion: Motion
    private lateinit var yMotion: Motion
    private var effect: Motion? = null
    private var hidden = false
    private var watch: FrameWatch? = null
    private var dragging = false
    private var moved = false
    private var downX = 0f
    private var downY = 0f
    private var slop = 0
    private val xDrag = DragTracker()
    private val yDrag = DragTracker()
    private val from = RectF()
    private val to = RectF()
    private val origin = IntArray(2)
    private val point = IntArray(2)
    private val finishGenie: () -> Unit = { stage.visibility = if (hidden) View.INVISIBLE else View.VISIBLE }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        Look.initLanguage(this)
        root = FrameLayout(this).apply { clipChildren = false }
        slop = ViewConfiguration.get(this).scaledTouchSlop
        watch = FrameWatch.of(root)
        val source = BackdropSource(this)
        root.addView(source, MATCH_PARENT, MATCH_PARENT)
        val rows = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        repeat(48) { i ->
            val accent = Accent.entries[i % Accent.entries.size]
            val row = object : FrameLayout(this) {
                private val bars = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                    color = palette.onAccent
                    alpha = 110
                    strokeWidth = Ui.dp(context, Dim.LIGHT_GAP / 2)
                }
                private val step = px(Dim.DOCK_CELL)
                override fun onDraw(canvas: Canvas) {
                    super.onDraw(canvas)
                    var x = -step
                    while (x < width) {
                        canvas.drawLine(x.toFloat(), 0f, (x + step).toFloat(), height.toFloat(), bars)
                        x += step
                    }
                }
            }
            row.setBackgroundColor(if (palette.dark) accent.dark else accent.light)
            row.addView(label(Look.t(accent.vi, accent.en) + "  " + (i + 1)).apply {
                setTextColor(palette.text)
                gravity = Gravity.START or Gravity.CENTER_VERTICAL
                setPadding(pad, 0, pad, 0)
            }, MATCH_PARENT, MATCH_PARENT)
            rows.addView(row, MATCH_PARENT, px(Dim.DOCK_CELL))
        }
        source.addView(object : ScrollView(this) {
            private var watching = false
            private val stop = Runnable {
                if (watching) watch?.end()
                watching = false
            }

            override fun onScrollChanged(l: Int, t: Int, oldl: Int, oldt: Int) {
                super.onScrollChanged(l, t, oldl, oldt)
                if (!isAttachedToWindow) return
                if (!watching) watch?.begin(this)
                watching = true
                removeCallbacks(stop)
                postOnAnimationDelayed(stop, 48)
            }

            override fun onDetachedFromWindow() {
                removeCallbacks(stop)
                stop.run()
                super.onDetachedFromWindow()
            }
        }.apply { addView(rows) }, MATCH_PARENT, MATCH_PARENT)
        toolbar = GlassPane(this, GlassStyle.TOOLBAR, source)
        dock = GlassPane(this, GlassStyle.DOCK, source)
        stage = FrameLayout(this).apply { clipChildren = false }
        root.addView(stage, FrameLayout.LayoutParams(px(Dim.SIDEBAR), px(Dim.ROW * 2), Gravity.CENTER))
        card = GlassPane(this, GlassStyle.PANEL, source)
        stage.addView(card, MATCH_PARENT, MATCH_PARENT)
        genie = Genie(root)
        xMotion = Motion(stage, Springs.MOVE) { stage.translationX = it }
        yMotion = Motion(stage, Springs.MOVE) { stage.translationY = it }
        title = label(Look.t("Kéo thử", "Drag me"))
        card.addView(title, MATCH_PARENT, MATCH_PARENT)
        card.contentDescription = Look.t("Kéo tấm kính, bấm để về giữa", "Drag glass, press to center")
        card.isFocusable = true
        card.foreground = states()
        card.setOnClickListener {
            xMotion.snap(stage.translationX)
            yMotion.snap(stage.translationY)
            xMotion.to(0f)
            yMotion.to(0f)
        }
        card.setOnTouchListener { _, e -> drag(e) }
        root.addView(toolbar, FrameLayout.LayoutParams(MATCH_PARENT, px(Dim.TITLE), Gravity.TOP))
        root.addView(dock, FrameLayout.LayoutParams(MATCH_PARENT, px(Dim.DOCK_CELL), Gravity.BOTTOM).apply {
            setMargins(pad, 0, pad, pad / 2)
        })
        controls()
        setContentView(root)
    }

    private fun label(name: String) = Ui.style(TextView(this), Type.BODY, 500).apply {
        text = name
        gravity = Gravity.CENTER
    }

    private fun states() = StateListDrawable().apply {
        fun state(id: Int, fill: Int, focus: Boolean = false) {
            addState(intArrayOf(id), GradientDrawable().apply {
                cornerRadius = Ui.dp(this@GlassLab, Dim.CONTROL_R)
                setColor(fill)
                if (focus) setStroke(px(Dim.LIGHT_GAP / 4), palette.accent)
            })
        }
        state(android.R.attr.state_pressed, palette.press)
        state(android.R.attr.state_focused, palette.hover, true)
        state(android.R.attr.state_hovered, palette.hover)
    }

    private fun controls() {
        val bar = LinearLayout(this).apply {
            gravity = Gravity.CENTER_VERTICAL
            setPadding(pad, 0, pad, 0)
        }
        toolbar.addView(bar, MATCH_PARENT, MATCH_PARENT)
        val status = Counter()
        watch?.onChange = { status.invalidate() }
        bar.addView(status, LinearLayout.LayoutParams(0, MATCH_PARENT, 1f))
        val opacity = Look.t("Độ đục", "Opacity")
        bar.addView(label(opacity))
        bar.addView(SeekBar(this).apply {
            max = 100
            progress = (Ui.glassAmount(context) * max).toInt()
            contentDescription = opacity
            thumbTintList = ColorStateList.valueOf(palette.accent)
            progressTintList = thumbTintList
            background = states()
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(bar: SeekBar, progress: Int, user: Boolean) {
                    val amount = progress / 100f
                    toolbar.previewAmount(amount)
                    dock.previewAmount(amount)
                    card.previewAmount(amount)
                }
                override fun onStartTrackingTouch(bar: SeekBar) = Unit
                override fun onStopTrackingTouch(bar: SeekBar) = Unit
            })
        }, px(Dim.SIDEBAR), MATCH_PARENT)
        val actions = LinearLayout(this).apply { gravity = Gravity.CENTER }
        // Làm giống Dock thật để phát hiện trường hợp kính che con cùng cha.
        root.addView(HorizontalScrollView(this).apply {
            isFillViewport = true
            isHorizontalScrollBarEnabled = false
            addView(actions, WRAP_CONTENT, MATCH_PARENT)
        }, FrameLayout.LayoutParams(MATCH_PARENT, px(Dim.DOCK_CELL), Gravity.BOTTOM).apply {
            setMargins(pad * 2, 0, pad * 2, pad / 2)
        })
        fun button(name: String, spec: SpringSpec): View {
            val button = label(name).apply {
                contentDescription = name
                background = GradientDrawable().apply {
                    cornerRadius = Ui.dp(context, Dim.CONTROL_R)
                    setColor(palette.window)
                }
                foreground = states()
                minimumWidth = px(Dim.HIT)
                setPadding(pad, 0, pad, 0)
                isFocusable = true
                setOnClickListener { play(spec, name) }
            }
            actions.addView(button, LinearLayout.LayoutParams(WRAP_CONTENT, px(Dim.HIT)).apply {
                marginEnd = pad / 3
            })
            return button
        }
        button(Look.t("Mở", "Open"), Springs.WINDOW_OPEN)
        button(Look.t("Đóng", "Close"), Springs.WINDOW_CLOSE)
        destination = button(Look.t("Thu ↔ bung", "Minimize ↔ restore"), Springs.MINIMIZE)
        button(Look.t("Phóng", "Zoom"), Springs.ZOOM)
        button(Look.t("Dời", "Move"), Springs.MOVE)
        button(Look.t("Bảng", "Sheet"), Springs.SHEET)
        button(Look.t("Trang", "Page"), Springs.PAGE)
        button(Look.t("Núm", "Knob"), Springs.KNOB)
        button(Look.t("Tổng quan", "Overview"), Springs.OVERVIEW)
        button(Look.t("Game", "Game"), Springs.GAME)
        button(Look.t("Dock", "Dock"), Springs.DOCK)
    }

    private fun drag(e: MotionEvent): Boolean {
        val dx = ((root.width - stage.width) / 2f - pad).coerceAtLeast(0f)
        val dy = ((root.height - stage.height) / 2f - dock.height - pad).coerceAtLeast(0f)
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                reset()
                dragging = true
                moved = false
                downX = e.rawX
                downY = e.rawY
                watch?.begin(card)
                card.press = 1f
                xDrag.down(e.rawX, stage.translationX, e.eventTime)
                yDrag.down(e.rawY, stage.translationY, e.eventTime)
            }
            MotionEvent.ACTION_MOVE -> {
                if (abs(e.rawX - downX) > slop || abs(e.rawY - downY) > slop) moved = true
                stage.translationX = xDrag.move(e.rawX, e.eventTime, -dx, dx, pad.toFloat())
                stage.translationY = yDrag.move(e.rawY, e.eventTime, -dy, dy, pad.toFloat())
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                if (dragging) watch?.end()
                dragging = false
                card.press = 0f
                if (!moved && e.actionMasked == MotionEvent.ACTION_UP) return card.performClick()
                xDrag.move(e.rawX, e.eventTime, -dx, dx, pad.toFloat())
                yDrag.move(e.rawY, e.eventTime, -dy, dy, pad.toFloat())
                xMotion.snap(stage.translationX)
                yMotion.snap(stage.translationY)
                xMotion.to(xDrag.predicted().coerceIn(-dx, dx), xDrag.velocity)
                yMotion.to(yDrag.predicted().coerceIn(-dy, dy), yDrag.velocity)
            }
        }
        return true
    }

    private fun reset() {
        effect?.stop()
        xMotion.stop()
        yMotion.stop()
        genie.clear()
        hidden = false
        stage.visibility = View.VISIBLE
        stage.alpha = 1f
        stage.scaleX = 1f
        stage.scaleY = 1f
        card.translationX = 0f
        card.translationY = 0f
        card.press = 0f
    }

    private fun play(spec: SpringSpec, name: String) {
        if (dragging) return
        if (spec === Springs.MINIMIZE) {
            hidden = !hidden
            if (genie.running) {
                genie.reverse(finishGenie)
                return
            }
            val minimize = hidden
            reset()
            hidden = minimize
            val bitmap = Bitmap.createBitmap(stage.width, stage.height, Bitmap.Config.ARGB_8888)
            stage.draw(Canvas(bitmap))
            root.getLocationInWindow(origin)
            stage.getLocationInWindow(point)
            from.set(0f, 0f, stage.width.toFloat(), stage.height.toFloat())
            from.offset((point[0] - origin[0]).toFloat(), (point[1] - origin[1]).toFloat())
            destination.getLocationInWindow(point)
            to.set(0f, 0f, destination.width.toFloat(), destination.height.toFloat())
            to.offset((point[0] - origin[0]).toFloat(), (point[1] - origin[1]).toFloat())
            stage.visibility = View.INVISIBLE
            genie.start(bitmap, from, to, minimize, end = finishGenie)
            return
        }
        reset()
        stage.translationX = 0f
        stage.translationY = 0f
        title.text = name
        val amount = stage.width.toFloat()
        val calm = Ui.calm(this)
        val motion = Motion(stage, spec) { t ->
            val pulse = 1f - abs(2 * t - 1)
            val size = when (spec) {
                Springs.WINDOW_OPEN -> .25f + .75f * t
                Springs.WINDOW_CLOSE -> 1f - .04f * t
                Springs.ZOOM -> 1f + .5f * pulse
                Springs.OVERVIEW -> 1f - .4f * pulse
                Springs.GAME -> 1f + pulse
                Springs.KNOB -> 1f + .15f * pulse
                else -> 1f
            }
            stage.scaleX = size
            stage.scaleY = size
            if (spec === Springs.WINDOW_CLOSE) stage.alpha = (1 - t).coerceIn(0f, 1f)
            if (spec === Springs.MOVE) card.translationX = amount * pulse
            if (spec === Springs.SHEET) card.translationY = stage.height * (1 - t)
            if (spec === Springs.PAGE) card.translationX = amount * (1 - t)
            if (spec === Springs.KNOB) card.press = pulse
            if (spec === Springs.DOCK) card.translationY = -pad * pulse
        }
        effect = motion
        if (!calm) motion.snap(0f)
        motion.to(1f)
    }

    private inner class Counter : View(this@GlassLab) {
        private val labels = arrayOf(Look.t("Ảnh mờ", "Bitmap"), Look.t("Mờ", "Blur"), Look.t("Thấu kính", "Lens"))
        private val suffix = Look.t("  ·  Khung chậm  ", "  ·  Slow frames  ")
        private val digits = CharArray(10)
        private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = palette.text
            typeface = Ui.face(context, 500)
            textSize = label("").textSize
        }

        override fun onDraw(canvas: Canvas) {
            val name = labels[GlassTier.current(canvas.isHardwareAccelerated).ordinal]
            val baseline = (height - paint.ascent() - paint.descent()) / 2
            canvas.drawText(name, 0f, baseline, paint)
            val x = paint.measureText(name)
            canvas.drawText(suffix, x, baseline, paint)
            var n = FrameWatch.slowFrames
            var i = digits.size
            do {
                digits[--i] = '0' + n % 10
                n /= 10
            } while (n > 0)
            canvas.drawText(digits, i, digits.size - i, x + paint.measureText(suffix), baseline, paint)
        }
    }

    override fun onDestroy() {
        if (dragging) watch?.end()
        dragging = false
        watch?.onChange = null
        genie.clear()
        super.onDestroy()
    }
}
