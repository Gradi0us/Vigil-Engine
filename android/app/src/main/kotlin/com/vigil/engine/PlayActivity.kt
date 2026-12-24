package com.vigil.engine

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.hardware.input.InputManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.PowerManager
import android.os.VibrationEffect
import android.os.Vibrator
import android.text.InputType
import android.util.SparseIntArray
import android.view.Gravity
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import android.view.inputmethod.BaseInputConnection
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputConnection
import android.view.inputmethod.InputMethodManager
import android.widget.FrameLayout
import android.widget.TextView
import android.widget.Toast
import java.io.File
import kotlin.math.abs
import kotlin.math.max
import kotlin.math.roundToInt

/** Màn hình chạy một chương trình Windows, trong tiến trình :engine. Chương trình xong thì cả tiến trình kết thúc và màn hình này tự mất. */
class PlayActivity : Activity(), SurfaceHolder.Callback, Engine.Listener, InputManager.InputDeviceListener {
    companion object {
        const val EXE = "exe"
        const val ARGS = "args"
        const val SCREEN = "screen"
        const val PAD = "pad"
        const val DRAG = "drag"
        const val FPS = "fps"
        const val HINT = "hint"
        const val FLAGS = "flags"
    }
    private lateinit var screen: Screen
    private lateinit var keys: PadView
    private lateinit var corner: TextView
    private var started = false
    private var wide = 1280; private var high = 720
    private var drag = false                    // kéo ngón để di chuột tương đối, cho game góc nhìn thứ nhất
    private var hint = true; private var hinted = 0; private var period = 16_666_667L
    private val clock = Handler(Looper.getMainLooper())
    private var fps: FpsLog? = null

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        Engine.listener = this
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        Regex("(\\d+)x(\\d+)").matchEntire(intent.getStringExtra(SCREEN) ?: "")?.let { wide = max(160, it.groupValues[1].toInt()); high = max(120, it.groupValues[2].toInt()) }
        drag = intent.getBooleanExtra(DRAG, false); hint = intent.getBooleanExtra(HINT, true)
        screen = Screen(this); screen.holder.addCallback(this)
        keys = PadView(this, screen); keys.mode = PadView.Mode.entries.getOrElse(intent.getIntExtra(PAD, 0)) { PadView.Mode.NONE }
        corner = TextView(this).apply { setTextColor(Color.WHITE); setShadowLayer(4f, 0f, 0f, Color.BLACK); textSize = 12f; visibility = if (intent.getBooleanExtra(FPS, true)) View.VISIBLE else View.GONE }
        val box = FrameLayout(this)
        box.setBackgroundColor(Color.BLACK)
        box.addView(screen, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER))
        box.addView(keys, FrameLayout.LayoutParams(-1, -1))
        box.addView(corner, FrameLayout.LayoutParams(-2, -2, Gravity.TOP or Gravity.CENTER_HORIZONTAL))
        setContentView(box)
        screen.requestFocus()
        fastScreen()
        getSystemService(InputManager::class.java).registerInputDeviceListener(this, clock)
        try { startForegroundService(Intent(this, KeepService::class.java).putExtra(EXE, intent.getStringExtra(EXE))) } catch (_: IllegalStateException) { } // máy không cho: vẫn chơi được, chỉ dễ bị tắt khi ra nền
    }
    override fun onNewIntent(i: Intent?) { super.onNewIntent(i); if (i?.hasExtra(EXE) == true && i.getStringExtra(EXE) != intent.getStringExtra(EXE)) Toast.makeText(this, "Đang chạy chương trình khác. Đóng nó trước", Toast.LENGTH_LONG).show() }

    /** Chọn tần số quét cao nhất ở độ phân giải đang dùng, và báo cho engine một khung nên dài bao lâu. */
    private fun fastScreen() {
        @Suppress("DEPRECATION") val d = if (Build.VERSION.SDK_INT >= 30) display else windowManager.defaultDisplay
        val now = d?.mode ?: return
        val best = d.supportedModes.filter { it.physicalWidth == now.physicalWidth && it.physicalHeight == now.physicalHeight }.maxByOrNull { it.refreshRate } ?: now
        window.attributes = window.attributes.apply { preferredDisplayModeId = best.modeId; layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES }
        period = (1e9 / best.refreshRate).toLong()
        if (getSystemService(PowerManager::class.java).isSustainedPerformanceModeSupported && intent.getBooleanExtra("ben", false)) window.setSustainedPerformanceMode(true)
    }
    private fun hideBars() {
        if (Build.VERSION.SDK_INT >= 30) {
            window.setDecorFitsSystemWindows(false)
            window.insetsController?.apply { hide(WindowInsets.Type.systemBars()); systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE }
        } else @Suppress("DEPRECATION") {
            window.decorView.systemUiVisibility = View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
        }
    }
    override fun onWindowFocusChanged(has: Boolean) {
        super.onWindowFocusChanged(has)
        if (has) { hideBars(); if (drag) screen.requestPointerCapture() } else { keys.drop(); padsOff() }
    }
    private val beat = object : Runnable {
        override fun run() {
            if (started) { hinted = Engine.hint(hint, period); fps?.tick(hinted); corner.text = fps?.line ?: "" }
            clock.postDelayed(this, 500)
        }
    }
    override fun onResume() { super.onResume(); Engine.background(false); clock.post(beat) }
    override fun onPause() { clock.removeCallbacks(beat); Engine.background(true); super.onPause() }
    override fun onDestroy() {
        getSystemService(InputManager::class.java).unregisterInputDeviceListener(this)
        if (isFinishing) { stopService(Intent(this, KeepService::class.java)); if (started) Engine.stop() else android.os.Process.killProcess(android.os.Process.myPid()) } // tiến trình còn sạch cũng bỏ: lần sau cần biến môi trường mới
        super.onDestroy()
    }

    // ---- mặt vẽ ----
    override fun surfaceCreated(h: SurfaceHolder) {}
    override fun surfaceChanged(h: SurfaceHolder, format: Int, w: Int, hh: Int) {
        if (Build.VERSION.SDK_INT >= 30) h.surface.setFrameRate((1e9 / period).toFloat(), Surface.FRAME_RATE_COMPATIBILITY_DEFAULT)
        Engine.surface(h.surface)
        if (started) return
        started = true
        val exe = intent.getStringExtra(EXE) ?: return finish()
        fps = FpsLog(this, exe)
        val r = Engine.start(exe, intent.getStringArrayExtra(ARGS), Store.root(this).path, Store.tmp(this).path, Store.log(this).path, intent.getStringExtra(FLAGS) ?: "") // biến môi trường đã đặt trong App
        if (r != 0) { Toast.makeText(this, "Không khởi động được engine ($r)", Toast.LENGTH_LONG).show(); started = false; finish() }
    }
    override fun surfaceDestroyed(h: SurfaceHolder) { Engine.surface(null) } // về khi khung đang chép đã xong

    /** CPU đã vẽ lên mặt này nên Vulkan không nối được: ẩn rồi hiện lại để Android cấp mặt mới. */
    override fun renew() = runOnUiThread {
        screen.visibility = View.INVISIBLE
        screen.post { screen.visibility = View.VISIBLE; screen.requestFocus(); if (drag) screen.requestPointerCapture() }
    }

    // ---- rung: ưu tiên rung của chính tay cầm ----
    override fun rumble(pad: Int, low: Int, high: Int) {
        var v: Vibrator? = null
        for (i in 0 until slots.size()) if (slots.valueAt(i) == pad) v = InputDevice.getDevice(slots.keyAt(i))?.vibrator?.takeIf { it.hasVibrator() }
        val use = v ?: getSystemService(Vibrator::class.java) ?: return
        val power = max(low, high) shr 8
        if (power == 0) use.cancel() else use.vibrate(VibrationEffect.createOneShot(1000, max(1, power))) // game giữ rung thì gọi lại; quên tắt thì tự hết sau một giây
    }

    // ---- menu ----
    @Deprecated("Android 13 trở lên có cách khác, nhưng app đã xin giữ cách này trong manifest")
    override fun onBackPressed() {
        val rows = arrayOf("Bàn phím", "Nút ảo: ${keys.mode.label}", if (drag) "Chuột: kéo để xoay góc nhìn" else "Chuột: chạm đâu tới đó", if (corner.visibility == View.VISIBLE) "Ẩn số FPS" else "Hiện số FPS",
            if (hint) "Gợi ý hiệu năng: bật ($hinted luồng)" else "Gợi ý hiệu năng: tắt", "Công tắc tối ưu đổi được ngay", "Ghi bảng tối ưu ra tệp", "Đóng chương trình")
        AlertDialog.Builder(this).setItems(rows) { _, i ->
            when (i) {
                0 -> { screen.requestFocus(); getSystemService(InputMethodManager::class.java).showSoftInput(screen, 0) }
                1 -> keys.mode = PadView.Mode.entries[(keys.mode.ordinal + 1) % PadView.Mode.entries.size]
                2 -> { drag = !drag; screen.cancel(); if (drag) screen.requestPointerCapture() else screen.releasePointerCapture() }
                3 -> corner.visibility = if (corner.visibility == View.VISIBLE) View.GONE else View.VISIBLE
                4 -> hint = !hint
                5 -> liveOpts()
                6 -> report()
                7 -> Engine.stop()
            }
        }.show()
    }
    private fun liveOpts() {
        val live = Engine.optList().filter { it.live }
        AlertDialog.Builder(this).setTitle("Đổi và nhìn FPS")
            .setMultiChoiceItems(live.map { "${it.name}: ${it.what}" }.toTypedArray(), BooleanArray(live.size) { live[it].on }) { _, i, on -> Engine.optSet(live[i].name, on) }
            .setPositiveButton("Xong", null).show()
    }
    private fun report() {
        val f = File(Store.results(this), "bang-${Store.stamp()}.txt")
        f.writeBytes(DeviceReport.device(this).toByteArray() + (Engine.optReport() ?: ByteArray(0)))
        Toast.makeText(this, "Đã ghi ${f.name}", Toast.LENGTH_LONG).show()
    }

    // ---- tay cầm thật ----
    private val slots = SparseIntArray()         // mã thiết bị -> ghế 0..3
    private class Pad { var buttons = 0; var hat = 0; val axes = FloatArray(6) }
    private val pads = Array(4) { Pad() }
    private fun slot(device: Int): Int {
        val had = slots.get(device, -1)
        if (had >= 0) return had
        val s = (0..3).firstOrNull { k -> (0 until slots.size()).none { slots.valueAt(it) == k } } ?: return -1
        slots.put(device, s)
        return s
    }
    private fun send(s: Int) {
        val p = pads[s]
        fun stick(v: Float) = (v * 32767).roundToInt().coerceIn(-32768, 32767)
        Engine.pad(s, true, p.buttons or p.hat, (p.axes[4] * 255).roundToInt().coerceIn(0, 255), (p.axes[5] * 255).roundToInt().coerceIn(0, 255), stick(p.axes[0]), stick(p.axes[1]), stick(p.axes[2]), stick(p.axes[3]))
    }
    private fun padsOff() { for (i in 0 until slots.size()) { val s = slots.valueAt(i); pads[s].apply { buttons = 0; hat = 0; axes.fill(0f) }; send(s) } }
    override fun onInputDeviceAdded(id: Int) {}
    override fun onInputDeviceChanged(id: Int) {}
    override fun onInputDeviceRemoved(id: Int) { val s = slots.get(id, -1); if (s >= 0) { slots.delete(id); Engine.pad(s, false, 0, 0, 0, 0, 0, 0, 0) } }
    private fun padBit(key: Int) = when (key) { // XINPUT_GAMEPAD_*
        KeyEvent.KEYCODE_BUTTON_A -> 0x1000; KeyEvent.KEYCODE_BUTTON_B -> 0x2000; KeyEvent.KEYCODE_BUTTON_X -> 0x4000; KeyEvent.KEYCODE_BUTTON_Y -> 0x8000
        KeyEvent.KEYCODE_BUTTON_L1 -> 0x100; KeyEvent.KEYCODE_BUTTON_R1 -> 0x200; KeyEvent.KEYCODE_BUTTON_START -> 0x10; KeyEvent.KEYCODE_BUTTON_SELECT -> 0x20
        KeyEvent.KEYCODE_BUTTON_THUMBL -> 0x40; KeyEvent.KEYCODE_BUTTON_THUMBR -> 0x80; KeyEvent.KEYCODE_BUTTON_MODE -> 0x400
        else -> 0
    }
    override fun dispatchKeyEvent(e: KeyEvent): Boolean {
        val down = e.action == KeyEvent.ACTION_DOWN; val pad = e.isFromSource(InputDevice.SOURCE_GAMEPAD) || e.isFromSource(InputDevice.SOURCE_JOYSTICK)
        val bit = padBit(e.keyCode) or if (!pad) 0 else when (e.keyCode) { KeyEvent.KEYCODE_DPAD_UP -> 1; KeyEvent.KEYCODE_DPAD_DOWN -> 2; KeyEvent.KEYCODE_DPAD_LEFT -> 4; KeyEvent.KEYCODE_DPAD_RIGHT -> 8; else -> 0 }
        val trigger = when (e.keyCode) { KeyEvent.KEYCODE_BUTTON_L2 -> 4; KeyEvent.KEYCODE_BUTTON_R2 -> 5; else -> -1 }
        if (bit != 0 || trigger >= 0) {
            val s = slot(e.deviceId); if (s < 0) return true
            if (bit != 0) pads[s].buttons = if (down) pads[s].buttons or bit else pads[s].buttons and bit.inv()
            else if (InputDevice.getDevice(e.deviceId)?.getMotionRange(if (trigger == 4) MotionEvent.AXIS_LTRIGGER else MotionEvent.AXIS_RTRIGGER) == null) pads[s].axes[trigger] = if (down) 1f else 0f // cò chỉ có bật và tắt
            send(s)
            return true
        }
        if (e.keyCode == KeyEvent.KEYCODE_BACK || e.keyCode == KeyEvent.KEYCODE_VOLUME_UP || e.keyCode == KeyEvent.KEYCODE_VOLUME_DOWN) return super.dispatchKeyEvent(e)
        return ((e.action == KeyEvent.ACTION_DOWN || e.action == KeyEvent.ACTION_UP) && Engine.key(e.keyCode, down)) || super.dispatchKeyEvent(e)
    }
    override fun onGenericMotionEvent(e: MotionEvent): Boolean {
        if (!e.isFromSource(InputDevice.SOURCE_JOYSTICK)) return super.onGenericMotionEvent(e)
        val s = slot(e.deviceId); if (s < 0) return true
        val p = pads[s]
        fun dead(v: Float) = if (abs(v) < .05f) 0f else v // chỉ bỏ độ rơ của cần; vùng chết thật là việc của game
        p.axes[0] = dead(e.getAxisValue(MotionEvent.AXIS_X)); p.axes[1] = -dead(e.getAxisValue(MotionEvent.AXIS_Y)); p.axes[2] = dead(e.getAxisValue(MotionEvent.AXIS_Z)); p.axes[3] = -dead(e.getAxisValue(MotionEvent.AXIS_RZ))
        p.axes[4] = max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE)); p.axes[5] = max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS))
        val hx = e.getAxisValue(MotionEvent.AXIS_HAT_X); val hy = e.getAxisValue(MotionEvent.AXIS_HAT_Y)
        p.hat = (if (hy < -.5f) 1 else 0) or (if (hy > .5f) 2 else 0) or (if (hx < -.5f) 4 else 0) or (if (hx > .5f) 8 else 0)
        send(s)
        return true
    }

    /** Mặt vẽ giữ đúng tỉ lệ của màn hình ảo, nhận chạm, chuột và bàn phím mềm. */
    private inner class Screen(c: Context) : SurfaceView(c), PadView.Mouse {
        private var mouse = 0
        init { isFocusable = true; isFocusableInTouchMode = true }
        override fun onMeasure(w: Int, h: Int) {
            var mw = MeasureSpec.getSize(w); var mh = MeasureSpec.getSize(h)
            if (mw.toLong() * high > mh.toLong() * wide) mw = (mh.toLong() * wide / high).toInt() else mh = (mw.toLong() * high / wide).toInt()
            setMeasuredDimension(mw, mh)
        }

        // ---- ngón tay: toạ độ của khung chứa, tự trừ lề ----
        private var first = -1; private var second = -1; private var px = 0f; private var py = 0f; private var moved = 0f; private var since = 0L; private var twice = false
        private fun nx(x: Float) = (x - left) / max(1, width); private fun ny(y: Float) = (y - top) / max(1, height)
        override fun down(id: Int, x: Float, y: Float) {
            if (first < 0) { first = id; px = x; py = y; moved = 0f; since = System.currentTimeMillis(); twice = false; if (!drag) Engine.touch(Engine.DOWN, 0, nx(x), ny(y)) }
            else if (second < 0) { second = id; twice = true; if (!drag) Engine.touch(Engine.DOWN, 1, nx(x), ny(y)) }
        }
        override fun move(id: Int, x: Float, y: Float) {
            if (!drag) { if (id == first || id == second) Engine.touch(Engine.MOVE, if (id == first) 0 else 1, nx(x), ny(y)); return }
            if (id != first) return
            val dx = ((x - px) * wide / max(1, width)).roundToInt(); val dy = ((y - py) * high / max(1, height)).roundToInt()
            moved += abs(x - px) + abs(y - py)
            if (dx != 0) px = x
            if (dy != 0) py = y                  // phần lẻ để dành cho lần sau
            Engine.motion(dx, dy)
        }
        override fun up(id: Int, x: Float, y: Float) {
            if (id != first && id != second) return
            if (!drag) Engine.touch(Engine.UP, if (id == first) 0 else 1, nx(x), ny(y))
            else if (id == first && moved < 24 && System.currentTimeMillis() - since < 250) { val b = if (twice) 1 else 0; Engine.button(b, true); postDelayed({ Engine.button(b, false) }, 40) } // chạm nhanh là bấm; hai ngón là chuột phải
            if (id == first) first = -1 else second = -1
        }
        override fun cancel() { if (first >= 0 || second >= 0) { first = -1; second = -1; Engine.touch(Engine.CANCEL, 0, 0f, 0f) } }

        // ---- chuột thật ----
        private fun buttonsOf(e: MotionEvent) {
            val now = e.buttonState; val diff = now xor mouse
            intArrayOf(MotionEvent.BUTTON_PRIMARY, MotionEvent.BUTTON_SECONDARY, MotionEvent.BUTTON_TERTIARY, MotionEvent.BUTTON_BACK, MotionEvent.BUTTON_FORWARD).forEachIndexed { i, b -> if (diff and b != 0) Engine.button(i, now and b != 0) }
            mouse = now
        }
        private fun mouseAt(e: MotionEvent) { Engine.pointer(e.x / max(1, width), e.y / max(1, height)); buttonsOf(e) }
        override fun onTouchEvent(e: MotionEvent): Boolean {
            if (e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE) { mouseAt(e); if (drag && !hasPointerCapture()) requestPointerCapture(); return true }
            val i = e.actionIndex
            when (e.actionMasked) {
                MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> down(e.getPointerId(i), e.getX(i) + left, e.getY(i) + top)
                MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> up(e.getPointerId(i), e.getX(i) + left, e.getY(i) + top)
                MotionEvent.ACTION_CANCEL -> cancel()
                MotionEvent.ACTION_MOVE -> for (k in 0 until e.pointerCount) move(e.getPointerId(k), e.getX(k) + left, e.getY(k) + top)
            }
            return true
        }
        override fun onGenericMotionEvent(e: MotionEvent): Boolean {
            if (!e.isFromSource(InputDevice.SOURCE_CLASS_POINTER)) return super.onGenericMotionEvent(e)
            if (e.actionMasked == MotionEvent.ACTION_SCROLL) Engine.wheel((e.getAxisValue(MotionEvent.AXIS_VSCROLL) * 120).roundToInt()) else mouseAt(e)
            return true
        }
        override fun onCapturedPointerEvent(e: MotionEvent): Boolean { // chuột bị bắt: x, y là độ dời
            if (e.actionMasked == MotionEvent.ACTION_SCROLL) { Engine.wheel((e.getAxisValue(MotionEvent.AXIS_VSCROLL) * 120).roundToInt()); return true }
            var dx = e.x; var dy = e.y
            for (i in 0 until e.historySize) { dx += e.getHistoricalX(i); dy += e.getHistoricalY(i) }
            Engine.motion(dx.roundToInt(), dy.roundToInt()); buttonsOf(e)
            return true
        }

        // ---- bàn phím mềm: chữ đã ghép xong mới gửi, nên gõ tiếng Việt có dấu được ----
        override fun onCheckIsTextEditor() = true
        override fun onCreateInputConnection(out: EditorInfo): InputConnection {
            out.inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
            out.imeOptions = EditorInfo.IME_FLAG_NO_FULLSCREEN or EditorInfo.IME_FLAG_NO_EXTRACT_UI
            return object : BaseInputConnection(this, false) {
                override fun commitText(s: CharSequence, at: Int): Boolean { s.toString().codePoints().forEach { Engine.text(it) }; return true }
                override fun setComposingText(s: CharSequence, at: Int) = true
                override fun deleteSurroundingText(before: Int, after: Int): Boolean { repeat(before) { Engine.key(KeyEvent.KEYCODE_DEL, true); Engine.key(KeyEvent.KEYCODE_DEL, false) }; return true }
            }
        }
    }
}
