package com.vigil.engine

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.util.SparseArray
import android.view.MotionEvent
import android.view.View
import kotlin.math.hypot
import kotlin.math.min
import kotlin.math.roundToInt

/** Nút ảo phủ lên màn hình chơi. Ngón nào không chạm nút thì chuyển cho phần chuột. */
class PadView internal constructor(c: Context, private val free: Mouse, private val player: ControllerState) : View(c) {
    /** Phần nhận những ngón không chạm nút, toạ độ theo cả màn hình. */
    interface Mouse {
        fun down(id: Int, x: Float, y: Float)
        fun move(id: Int, x: Float, y: Float)
        fun up(id: Int, x: Float, y: Float)
        fun cancel()
        fun virtualButton(button: Int, down: Boolean)
    }
    enum class Mode(private val vi: String, private val en: String) {
        NONE("Không hiện nút", "Off"), PAD("Tay cầm ảo", "Gamepad"), KEYS("Phím và chuột ảo", "Keys & mouse");
        val label get() = Look.t(vi, en)
    }

    // x, y theo phần của chiều rộng, chiều cao; r theo phần của chiều cao
    private class Knob(val label: String, val x: Float, val y: Float, val r: Float, val kind: Int, val code: Int)
    private companion object {
        const val STICK_L = 0
        const val STICK_R = 1
        const val WASD = 2
        const val BUTTON = 3   // bit của XINPUT_GAMEPAD
        const val TRIGGER = 4  // 0 trái, 1 phải
        const val KEY = 5      // mã phím ảo của Windows
        const val MOUSE = 6    // 0 trái, 1 phải, 2 giữa
    }
    private val pad = listOf(
        Knob("", .13f, .68f, .17f, STICK_L, 0), Knob("", .70f, .78f, .14f, STICK_R, 0),
        Knob("A", .90f, .72f, .062f, BUTTON, 0x1000), Knob("B", .95f, .58f, .062f, BUTTON, 0x2000), Knob("X", .85f, .58f, .062f, BUTTON, 0x4000), Knob("Y", .90f, .44f, .062f, BUTTON, 0x8000),
        Knob("LT", .06f, .10f, .065f, TRIGGER, 0), Knob("LB", .15f, .10f, .055f, BUTTON, 0x100), Knob("RT", .94f, .10f, .065f, TRIGGER, 1), Knob("RB", .85f, .10f, .055f, BUTTON, 0x200),
        Knob("▲", .33f, .70f, .045f, BUTTON, 1), Knob("▼", .33f, .92f, .045f, BUTTON, 2), Knob("◀", .28f, .81f, .045f, BUTTON, 4), Knob("▶", .38f, .81f, .045f, BUTTON, 8),
        Knob("Back", .43f, .08f, .045f, BUTTON, 0x20), Knob("Start", .57f, .08f, .045f, BUTTON, 0x10), Knob("L3", .25f, .50f, .042f, BUTTON, 0x40), Knob("R3", .60f, .60f, .042f, BUTTON, 0x80))
    private val keys = listOf(
        Knob("", .13f, .68f, .17f, WASD, 0),
        Knob(Look.t("Trái", "Left"), .92f, .55f, .075f, MOUSE, 0), Knob(Look.t("Phải", "Right"), .92f, .78f, .065f, MOUSE, 1), Knob(Look.t("Giữa", "Middle"), .82f, .88f, .045f, MOUSE, 2),
        Knob(Look.t("Cách", "Space"), .81f, .70f, .06f, KEY, 0x20), Knob("Shift", .04f, .40f, .045f, KEY, 0xA0), Knob("Ctrl", .28f, .90f, .045f, KEY, 0xA2),
        Knob("E", .74f, .56f, .045f, KEY, 'E'.code), Knob("R", .81f, .48f, .045f, KEY, 'R'.code), Knob("F", .74f, .84f, .045f, KEY, 'F'.code), Knob("Q", .22f, .40f, .045f, KEY, 'Q'.code),
        Knob("Esc", .05f, .08f, .045f, KEY, 0x1B), Knob("Tab", .13f, .08f, .045f, KEY, 0x09), Knob("Enter", .95f, .08f, .045f, KEY, 0x0D),
        Knob("1", .38f, .07f, .04f, KEY, '1'.code), Knob("2", .44f, .07f, .04f, KEY, '2'.code), Knob("3", .50f, .07f, .04f, KEY, '3'.code), Knob("4", .56f, .07f, .04f, KEY, '4'.code))

    var mode = Mode.NONE
        set(v) { releaseAll(); field = v; visibility = if (v == Mode.NONE) GONE else VISIBLE; invalidate() }
    private val shown get() = when (mode) { Mode.PAD -> pad; Mode.KEYS -> keys; Mode.NONE -> emptyList() }
    private class Held(val knob: Knob?, var x: Float, var y: Float) {
        var dx = 0f
        var dy = 0f
    }
    private val held = SparseArray<Held>()
    private var buttons = 0; private var lt = 0; private var rt = 0; private var lx = 0; private var ly = 0; private var rx = 0; private var ry = 0; private var walking = 0

    private val ring = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeWidth = 3f; color = Color.argb(130, 255, 255, 255) }
    private val body = Paint(Paint.ANTI_ALIAS_FLAG)
    private val words = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(200, 255, 255, 255); textAlign = Paint.Align.CENTER }

    override fun onDraw(g: Canvas) {
        for (k in shown) {
            val x = k.x * width; val y = k.y * height; val r = k.r * height
            var on: Held? = null
            for (i in 0 until held.size()) if (held.valueAt(i).knob === k) on = held.valueAt(i)
            body.color = if (on != null) Color.argb(110, 90, 170, 255) else Color.argb(50, 0, 0, 0)
            g.drawCircle(x, y, r, body); g.drawCircle(x, y, r, ring)
            if (k.kind <= WASD) {
                val dx = on?.dx ?: 0f; val dy = on?.dy ?: 0f
                body.color = Color.argb(120, 255, 255, 255); g.drawCircle(x + dx * r * .6f, y + dy * r * .6f, r * .4f, body)
            } else { words.textSize = min(r * .8f, r * 2.4f / k.label.length); g.drawText(k.label, x, y + words.textSize * .35f, words) }
        }
    }
    /** Độ nghiêng của cần, -1..1, đã trừ vùng chết ở giữa. */
    private fun lean(k: Knob, h: Held) {
        val r = k.r * maxOf(1, height)
        val dx = (h.x - k.x * width) / r; val dy = (h.y - k.y * height) / r
        val d = hypot(dx, dy)
        val s = if (!d.isFinite() || d < .12f) 0f else min(1f, (d - .12f) / .75f) / d
        h.dx = if (s == 0f) 0f else dx * s
        h.dy = if (s == 0f) 0f else dy * s
    }
    private fun apply(k: Knob, h: Held?) {
        val on = h != null
        if (h != null && k.kind <= WASD) lean(k, h)
        val dx = h?.dx ?: 0f; val dy = h?.dy ?: 0f
        when (k.kind) {
            STICK_L -> { lx = (dx * 32767).roundToInt(); ly = (-dy * 32767).roundToInt() }
            STICK_R -> { rx = (dx * 32767).roundToInt(); ry = (-dy * 32767).roundToInt() }
            WASD -> {
                val now = (if (dy < -.38f) 1 else 0) or (if (dx < -.38f) 2 else 0) or (if (dy > .38f) 4 else 0) or (if (dx > .38f) 8 else 0)
                "WASD".forEachIndexed { i, ch -> if ((now xor walking) shr i and 1 != 0) Engine.vk(ch.code, now shr i and 1 != 0) }
                walking = now; return
            }
            BUTTON -> buttons = if (on) buttons or k.code else buttons and k.code.inv()
            TRIGGER -> if (k.code == 0) lt = if (on) 255 else 0 else rt = if (on) 255 else 0
            KEY -> { Engine.vk(k.code, on); return }
            MOUSE -> { free.virtualButton(k.code, on); return }
        }
        player.overlay(buttons, lt, rt, lx, ly, rx, ry)
    }
    private fun owner(k: Knob): Held? {
        for (i in held.size() - 1 downTo 0) if (held.valueAt(i).knob === k) return held.valueAt(i)
        return null
    }
    private fun releaseAll() {
        // Drop all touch axes and buttons in one XInput packet.
        for (i in held.size() - 1 downTo 0) {
            val k = held.valueAt(i).knob
            held.removeAt(i)
            if (k != null && k.kind >= WASD && k.kind != BUTTON && k.kind != TRIGGER && owner(k) == null)
                apply(k, null)
        }
        buttons = 0; lt = 0; rt = 0; lx = 0; ly = 0; rx = 0; ry = 0
        player.overlay(0, 0, 0, 0, 0, 0, 0)
        free.cancel()
    }
    fun drop() { releaseAll(); invalidate() }

    override fun onTouchEvent(e: MotionEvent): Boolean {
        // Let ScreenView behind this overlay receive actual mouse clicks.
        if (e.isFromSource(android.view.InputDevice.SOURCE_MOUSE) ||
            e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE) return false
        val i = e.actionIndex; val id = e.getPointerId(i)
        var redraw = false
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val x = e.getX(i); val y = e.getY(i)
                var closest: Knob? = null
                var best = Float.MAX_VALUE
                for (key in shown) {
                    val dx = x - key.x * width; val dy = y - key.y * height
                    val d = dx * dx + dy * dy; val r = key.r * height * 1.2f
                    if (d <= r * r && d < best) { closest = key; best = d }
                }
                val k = closest
                val h = Held(k, x, y)
                val first = k != null && owner(k) == null
                held.put(id, h)
                if (k == null) free.down(id, x, y)
                else if (first || k.kind <= WASD && owner(k) === h) {
                    apply(k, h)
                    redraw = true
                }
            }
            MotionEvent.ACTION_MOVE -> for (n in 0 until e.pointerCount) {
                val h = held.get(e.getPointerId(n)) ?: continue
                if (h.x == e.getX(n) && h.y == e.getY(n)) continue
                h.x = e.getX(n); h.y = e.getY(n)
                if (h.knob == null) free.move(e.getPointerId(n), h.x, h.y)
                else if (h.knob.kind <= WASD && owner(h.knob) === h) {
                    apply(h.knob, h)
                    redraw = true
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                val h = held.get(id); held.remove(id)
                val k = h?.knob
                if (k != null) {
                    val remaining = owner(k)
                    if (remaining == null || k.kind <= WASD) {
                        apply(k, remaining)
                        redraw = true
                    }
                } else if (h != null) free.up(id, e.getX(i), e.getY(i))
            }
            MotionEvent.ACTION_CANCEL -> { releaseAll(); redraw = true }
        }
        // Camera drags and movement within a held button do not change the overlay.
        if (redraw) invalidate()
        return true
    }
}
