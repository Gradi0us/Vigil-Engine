package com.vigil.engine

import android.content.Context
import android.hardware.input.InputManager
import android.os.SystemClock
import android.text.InputType
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.SurfaceView
import android.view.inputmethod.BaseInputConnection
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputConnection
import kotlin.math.max

/** Mặt vẽ giữ đúng tỉ lệ của màn hình ảo, nhận chạm, chuột và bàn phím mềm. */
class ScreenView(c: Context, private val wide: Int, private val high: Int, var drag: Boolean = false) : SurfaceView(c), PadView.Mouse {
    private var dragWidth = wide
    private var dragHeight = high
    fun dragSize(w: Int, h: Int) { dragWidth = w; dragHeight = h }
    private val physical = PhysicalInput(Engine::key, Engine::button, Engine::motion, Engine::wheel)
    private val input = c.getSystemService(InputManager::class.java)
    private val devices = object : InputManager.InputDeviceListener {
        override fun onInputDeviceRemoved(id: Int) = physical.disconnect(id)
        // Capturing the pointer itself can reconfigure the device without unplugging it.
        override fun onInputDeviceChanged(id: Int) {}
        override fun onInputDeviceAdded(id: Int) {
            if (input.getInputDevice(id)?.supportsSource(InputDevice.SOURCE_MOUSE) == true)
                post { captureMouse() }
        }
    }
    var capture = drag
        set(value) {
            field = value
            physical.resetPointer()
            if (value) captureMouse() else if (hasPointerCapture()) releasePointerCapture()
        }
    fun captureMouse() {
        if (capture && isAttachedToWindow && hasWindowFocus() && isShown && !hasPointerCapture()) {
            requestFocus()
            requestPointerCapture()
        }
    }
    fun releaseHardware() = physical.releaseAll()
    fun hardwareKey(e: KeyEvent): Boolean =
        (e.action == KeyEvent.ACTION_DOWN || e.action == KeyEvent.ACTION_UP) &&
            physical.key(e.deviceId, e.keyCode, e.action == KeyEvent.ACTION_DOWN)
    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        input.registerInputDeviceListener(devices, handler)
    }
    override fun onDetachedFromWindow() {
        input.unregisterInputDeviceListener(devices)
        cancel()
        releaseHardware()
        super.onDetachedFromWindow()
    }
    override fun onWindowFocusChanged(hasWindowFocus: Boolean) {
        super.onWindowFocusChanged(hasWindowFocus)
        if (!hasWindowFocus) { cancel(); releaseHardware() }
    }
    override fun onPointerCaptureChange(hasCapture: Boolean) {
        super.onPointerCaptureChange(hasCapture)
        if (!hasCapture) physical.resetPointer()
    }
    init { isFocusable = true; isFocusableInTouchMode = true }
    override fun onMeasure(w: Int, h: Int) {
        var mw = MeasureSpec.getSize(w); var mh = MeasureSpec.getSize(h)
        val near = mw.toLong() * high * 100 / max(1L, mh.toLong() * wide); if (near in 98..102) { setMeasuredDimension(mw, mh); return } // lệch do làm tròn cỡ: lấp kín, không để viền
        if (mw.toLong() * high > mh.toLong() * wide) mw = (mh.toLong() * wide / high).toInt() else mh = (mw.toLong() * high / wide).toInt()
        setMeasuredDimension(mw, mh)
    }

    // ---- ngón tay: toạ độ của khung chứa, tự trừ lề ----
    private var first = -1; private var second = -1; private var twice = false
    private val camera = CameraDrag(Engine::motion)
    // Keep rapid taps, virtual buttons and real mouse presses independent.
    private val tapUp = Array(2) { b -> Runnable { physical.disconnect(Int.MIN_VALUE + b) } }
    private var touchButtons = 0
    override fun virtualButton(button: Int, down: Boolean) {
        val bit = 1 shl button
        touchButtons = if (down) touchButtons or bit else touchButtons and bit.inv()
        physical.buttons(Int.MIN_VALUE + 2, touchButtons)
    }
    private fun tap(button: Int) {
        val release = tapUp[button]
        removeCallbacks(release)
        release.run()
        physical.buttons(Int.MIN_VALUE + button, 1 shl button)
        if (!postDelayed(release, 40L)) release.run()
    }
    private fun nx(x: Float) = (x - left) / max(1, width); private fun ny(y: Float) = (y - top) / max(1, height)
    override fun down(id: Int, x: Float, y: Float) {
        if (first < 0) {
            first = id; twice = second >= 0
            if (drag) camera.start(x, y, SystemClock.uptimeMillis())
            else Engine.touch(Engine.DOWN, 0, nx(x), ny(y))
        }
        else if (second < 0) { second = id; twice = true; if (!drag) Engine.touch(Engine.DOWN, 1, nx(x), ny(y)) }
    }
    override fun move(id: Int, x: Float, y: Float) {
        if (!drag) { if (id == first || id == second) Engine.touch(Engine.MOVE, if (id == first) 0 else 1, nx(x), ny(y)); return }
        if (id != first) return
        camera.motion(x, y, dragWidth.toFloat() / max(1, width), dragHeight.toFloat() / max(1, height))
    }
    override fun up(id: Int, x: Float, y: Float) {
        if (id != first && id != second) return
        if (!drag) Engine.touch(Engine.UP, if (id == first) 0 else 1, nx(x), ny(y))
        else if (id == first) {
            move(id, x, y) // ACTION_UP may carry the last (or only) movement of a fast swipe.
            if (camera.isTap(SystemClock.uptimeMillis())) tap(if (twice) 1 else 0)
        }
        if (id == first) first = -1 else second = -1
    }
    override fun cancel() {
        for (release in tapUp) { removeCallbacks(release); release.run() }
        touchButtons = 0
        physical.disconnect(Int.MIN_VALUE + 2)
        if (first >= 0 || second >= 0) {
            first = -1; second = -1
            Engine.touch(Engine.CANCEL, 0, 0f, 0f)
        }
    }

    // ---- chuột thật ----
    private fun mouseAt(e: MotionEvent) {
        if (e.actionMasked == MotionEvent.ACTION_CANCEL) { physical.buttons(e.deviceId, 0); return }
        if (!hasPointerCapture() && !e.isFromSource(InputDevice.SOURCE_MOUSE_RELATIVE))
            Engine.pointer(e.x / max(1, width), e.y / max(1, height))
        physical.buttons(e.deviceId, e.buttonState)
        if (e.actionMasked == MotionEvent.ACTION_SCROLL)
            physical.wheel(e.deviceId, e.getAxisValue(MotionEvent.AXIS_VSCROLL))
    }
    override fun onTouchEvent(e: MotionEvent): Boolean {
        if (e.isFromSource(InputDevice.SOURCE_MOUSE) || e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE) {
            mouseAt(e)
            if (e.actionMasked == MotionEvent.ACTION_DOWN) captureMouse()
            return true
        }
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
        mouseAt(e)
        return true
    }
    override fun onCapturedPointerEvent(e: MotionEvent): Boolean { // chuột bị bắt: x, y là độ dời
        if (e.actionMasked == MotionEvent.ACTION_MOVE || e.actionMasked == MotionEvent.ACTION_HOVER_MOVE) {
            var dx = e.x; var dy = e.y
            for (i in 0 until e.historySize) { dx += e.getHistoricalX(i); dy += e.getHistoricalY(i) }
            physical.relative(e.deviceId, dx, dy)
        }
        mouseAt(e)
        return true
    }

    // ---- bàn phím mềm: chữ đã ghép xong mới gửi, nên gõ tiếng Việt có dấu được ----
    private var editor = context !is PlayActivity
    fun openKeyboard() {
        editor = true
        requestFocus()
        val ime = context.getSystemService(android.view.inputmethod.InputMethodManager::class.java)
        ime.restartInput(this)
        ime.showSoftInput(this, 0)
    }
    private var wasTyping = false
    override fun onApplyWindowInsets(insets: android.view.WindowInsets): android.view.WindowInsets {
        @Suppress("DEPRECATION")
        val up = if (android.os.Build.VERSION.SDK_INT >= 30) insets.isVisible(android.view.WindowInsets.Type.ime())
            else insets.systemWindowInsetBottom > height / 5
        if (context is PlayActivity && wasTyping && !up) {
            editor = false
            context.getSystemService(android.view.inputmethod.InputMethodManager::class.java).restartInput(this)
        }
        wasTyping = up
        return super.onApplyWindowInsets(insets)
    }
    override fun onCheckIsTextEditor() = editor
    /** Game toàn màn hình và bàn phím ảo đang ẩn: phím của bàn phím rời đi thẳng vào chương trình, không để bộ gõ của máy nuốt mất (Space, Enter, WASD). */
    @Suppress("DEPRECATION") private fun typing() = rootWindowInsets?.let { if (android.os.Build.VERSION.SDK_INT >= 30) it.isVisible(android.view.WindowInsets.Type.ime()) else it.systemWindowInsetBottom > height / 5 } == true
    override fun onKeyPreIme(code: Int, e: KeyEvent): Boolean {
        if (context !is PlayActivity || e.isSystem || typing()) return super.onKeyPreIme(code, e)
        return (e.action == KeyEvent.ACTION_DOWN || e.action == KeyEvent.ACTION_UP) && (context as PlayActivity).dispatchKeyEvent(e)
    }
    override fun onCreateInputConnection(out: EditorInfo): InputConnection? {
        if (!editor) return null
        out.inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
        out.imeOptions = EditorInfo.IME_FLAG_NO_FULLSCREEN or EditorInfo.IME_FLAG_NO_EXTRACT_UI
        return object : BaseInputConnection(this, false) {
            override fun commitText(s: CharSequence, at: Int): Boolean { s.toString().codePoints().forEach { Engine.text(it) }; return true }
            override fun setComposingText(s: CharSequence, at: Int) = true
            override fun deleteSurroundingText(before: Int, after: Int): Boolean { repeat(before) { Engine.key(KeyEvent.KEYCODE_DEL, true); Engine.key(KeyEvent.KEYCODE_DEL, false) }; return true }
        }
    }
}
