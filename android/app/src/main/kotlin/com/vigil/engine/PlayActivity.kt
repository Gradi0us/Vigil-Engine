package com.vigil.engine

import android.app.Activity
import android.content.Intent
import android.graphics.Color
import android.hardware.display.DisplayManager
import android.hardware.input.InputManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.PowerManager
import android.os.SystemClock
import android.os.VibrationEffect
import android.os.Vibrator
import android.util.SparseIntArray
import android.view.Gravity
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.Surface
import android.view.SurfaceHolder
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.Toast
import java.io.File
import kotlin.math.max
import kotlin.math.roundToInt

/** Màn hình chạy một chương trình Windows, trong tiến trình :engine. Chương trình xong thì cả tiến trình kết thúc và màn hình này tự mất. */
class PlayActivity : Activity(), SurfaceHolder.Callback, Engine.Listener, InputManager.InputDeviceListener {
    companion object {
        const val READY = "firstFrame"
        const val EXE = "exe"
        const val DRIVE = "com.vigil.engine.drive"
        const val ARGS = "args"
        const val SCREEN = "screen"
        const val PAD = "pad"
        const val DRAG = "drag"
        const val FPS = "fps"
        const val HINT = "hint"
        const val FLAGS = "flags"
    }
    private lateinit var screen: ScreenView
    private lateinit var box: FrameLayout
    private var keys: PadView? = null
    private var corner: MetricOverlay? = null
    private var session: PlaySession? = null
    private var first = true
    private var visible = false
    private var surfaceReady = false
    private val inputFocus = PlayInputFocus(::releaseInputs)
    private var mode = PadView.Mode.NONE
    private var started = false
    private var closing = false
    private var guestEnded = false
    private var wide = 1280; private var high = 720
    private var drag = false                    // kéo ngón để di chuột tương đối, cho game góc nhìn thứ nhất
    private var hint = true
    @Volatile private var hinted = 0
    private var metricMode = 0
    private var period = 16_666_667L
    private val cadence = DisplayCadence()
    private var requestedHz = 0f
    private var watchingDisplay = false
    private var watchingThermal = false
    private val displayEvents = object : DisplayManager.DisplayListener {
        override fun onDisplayAdded(id: Int) {}
        override fun onDisplayRemoved(id: Int) {}
        override fun onDisplayChanged(id: Int) {
            if (visible && !closing && screen.display?.displayId == id) updatePeriod()
        }
    }
    private val thermalEvents = PowerManager.OnThermalStatusChangedListener { level ->
        if (visible && !closing && cadence.thermal(level)) fastScreen()
    }
    private var fps: FpsLog? = null
    private var performanceRun: PerformanceRun? = null

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        // A live singleTask receives onNewIntent. A new instance from a stale
        // Recents card has lost its native process and must not replay the EXE.
        if (!intent.hasExtra(EXE) || intent.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0) {
            if (isTaskRoot) finishAndRemoveTask() else finish()
            return
        }
        Look.initLanguage(this)
        Engine.listener = this
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        Regex("(\\d+)x(\\d+)").matchEntire(intent.getStringExtra(SCREEN) ?: "")?.let { wide = max(160, it.groupValues[1].toInt()); high = max(120, it.groupValues[2].toInt()) }
        drag = intent.getBooleanExtra(DRAG, false); hint = intent.getBooleanExtra(HINT, true)
        screen = ScreenView(this, wide, high, drag); screen.holder.addCallback(this)
        screen.capture = Store.prefs(this).getBoolean("mouseCapture", drag)
        box = FrameLayout(this)
        box.addView(screen, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER))
        controls(PadView.Mode.entries.getOrElse(intent.getIntExtra(PAD, 0)) { PadView.Mode.NONE })
        metricMode = intent.getIntExtra("metric", if (intent.getBooleanExtra(FPS, false)) 1 else 0).coerceIn(0, 2)
        setContentView(box)
        screen.requestFocus()
        fastScreen()
        getSystemService(InputManager::class.java).registerInputDeviceListener(this, null)
        for (id in InputDevice.getDeviceIds()) onInputDeviceAdded(id)
        try { startForegroundService(Intent(this, KeepService::class.java).putExtra(EXE, intent.getStringExtra(EXE))) } catch (_: IllegalStateException) { } // máy không cho: vẫn chơi được, chỉ dễ bị tắt khi ra nền
    }
    override fun onNewIntent(i: Intent?) {
        super.onNewIntent(i)
        if (i == null) return
        if (i.hasExtra(EXE) && i.getStringExtra(EXE) != intent.getStringExtra(EXE)) {
            signal(i, false)
            Toast.makeText(this, Look.t("Đang chạy chương trình khác. Đóng nó trước", "Close the other program first."), Toast.LENGTH_LONG).show()
        } else if (i.hasExtra(READY)) {
            if (closing || !first) signal(i, !closing)
            else intent.putExtra(READY, receiver(i))
        }
    }

    @Suppress("DEPRECATION")
    private fun receiver(source: Intent) = source.getParcelableExtra<android.os.ResultReceiver>(READY)

    private fun signal(source: Intent, ready: Boolean) {
        val target = receiver(source) ?: return
        source.removeExtra(READY)
        target.send(if (ready) 1 else 0, null)
    }

    private fun fastScreen() {
        @Suppress("DEPRECATION") val d = if (Build.VERSION.SDK_INT >= 30) display else windowManager.defaultDisplay
        val now = d?.mode ?: return
        val modes = d.supportedModes.filter {
            it.physicalWidth == now.physicalWidth && it.physicalHeight == now.physicalHeight &&
                it.refreshRate.isFinite() && it.refreshRate > 0f
        }
        val best = modes.getOrNull(cadence.select(modes.map { it.refreshRate })) ?: now
        window.attributes = window.attributes.apply {
            preferredDisplayModeId = best.modeId
            layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
        }
        if (requestedHz != best.refreshRate) {
            requestedHz = best.refreshRate
            val surface = screen.holder.surface
            if (surface.isValid) requestRate(surface)
        }
        updatePeriod()
        if (getSystemService(PowerManager::class.java).isSustainedPerformanceModeSupported && intent.getBooleanExtra("ben", false)) window.setSustainedPerformanceMode(true)
    }

    private fun requestRate(surface: Surface) {
        if (Build.VERSION.SDK_INT >= 30 && requestedHz.isFinite() && requestedHz > 0f)
            surface.setFrameRate(requestedHz, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT)
    }

    // A mode request may be rejected by Android. Report the actual budget to ADPF.
    private fun updatePeriod() {
        val next = cadence.period(screen.display?.refreshRate, requestedHz)
        if (next == period) return
        period = next
        if (visible && started && !closing) hinted = Engine.hint(hint, period)
    }

    private fun watchDisplay() {
        getSystemService(DisplayManager::class.java).registerDisplayListener(displayEvents, null)
        watchingDisplay = true
        val power = getSystemService(PowerManager::class.java)
        try {
            power.addThermalStatusListener(mainExecutor, thermalEvents)
            watchingThermal = true
            if (cadence.thermal(power.currentThermalStatus)) fastScreen()
        } catch (_: RuntimeException) {
            // Some devices expose the API without providing a thermal service.
        }
        updatePeriod()
    }
    private fun unwatchDisplay() {
        if (watchingDisplay) getSystemService(DisplayManager::class.java).unregisterDisplayListener(displayEvents)
        if (watchingThermal) runCatching { getSystemService(PowerManager::class.java).removeThermalStatusListener(thermalEvents) }
        watchingDisplay = false
        watchingThermal = false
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
        if (!::screen.isInitialized || closing) return
        if (has) hideBars()
        updateInputFocus(has)
    }
    private fun updateInputFocus(focused: Boolean = hasWindowFocus()) {
        inputFocus.update(visible && !closing && !isFinishing, focused, surfaceReady, SystemClock.uptimeMillis())
        if (inputFocus.active) {
            if (!screen.isFocused) screen.requestFocus()
            screen.captureMouse()
        }
    }
    private fun releaseInputs() {
        if (!::screen.isInitialized) return
        if (screen.hasPointerCapture()) screen.releasePointerCapture()
        keys?.drop() ?: screen.cancel()
        screen.releaseHardware()
        for (pad in pads) pad.clear()
        stopRumble()
    }
    private fun controls(next: PadView.Mode) {
        mode = next
        keys?.let { it.drop(); box.removeView(it) }
        pads[0].virtual(next == PadView.Mode.PAD)
        keys = if (next == PadView.Mode.NONE) null else PadView(this, screen, pads[0]).also {
            it.mode = next
            box.addView(it, 1, FrameLayout.LayoutParams(-1, -1))
        }
    }
    private fun stopMetric() {
        corner?.let { box.removeView(it) }
        corner = null
        fps?.stop()
        fps = null
    }
    private fun startMetric() {
        if (closing || !started || !visible || fps != null) return
        val exe = intent.getStringExtra(EXE) ?: return
        if (metricMode == 0) {
            val run = performanceRun ?: return
            fps = FpsLog(this, exe, false, { hinted }, run, true) {}.also { it.start() }
            return
        }
        val d = resources.displayMetrics.density
        val pad = (6 * d).roundToInt()
        val panel = MetricOverlay(this).apply {
            setOnApplyWindowInsetsListener { _, insets ->
                translationX = (insets.displayCutout?.safeInsetLeft ?: 0).toFloat()
                translationY = (insets.displayCutout?.safeInsetTop ?: 0).toFloat()
                insets
            }
        }
        corner = panel
        box.addView(panel, FrameLayout.LayoutParams(-2, -2, Gravity.TOP or Gravity.LEFT).apply {
            topMargin = pad
            leftMargin = pad
        })
        fps = FpsLog(this, exe, metricMode == 2, { hinted }, performanceRun, false) { line ->
            runOnUiThread { if (corner === panel) panel.update(line) }
        }.also { it.start() }
    }
    private fun chooseMetric() {
        GlassDialog(this).setTitle("Vigil Metric")
            .setSingleChoiceItems(Store.metricLabels().toTypedArray(), metricMode) { dialog, i ->
                dialog.dismiss()
                if (i != metricMode) {
                    metricMode = i
                    when {
                        i == 0 || corner == null -> { stopMetric(); startMetric() }
                        else -> fps?.full = i == 2
                    }
                }
            }.show()
    }
    private fun frame() {
        if (first) {
            first = false
            performanceRun?.firstFrame()
            signal(intent, !closing)
        }
        if (!visible) return
        hinted = Engine.hint(hint, period)
    }
    override fun onResume() {
        super.onResume()
        if (!::screen.isInitialized || closing || isFinishing) return
        visible = true
        Engine.background(false)
        watchDisplay()
        updateInputFocus()
        startMetric()
    }
    override fun onPause() {
        visible = false
        // Snapshot scheduler state before metric I/O can delay the lifecycle callback.
        if (::screen.isInitialized) Engine.background(true)
        updateInputFocus()
        unwatchDisplay()
        stopMetric()
        performanceRun?.checkpoint()
        super.onPause()
    }
    internal fun flushSession() {
        session?.flush()
        fps?.flush()
    }
    internal fun closeGuest(outcome: String) {
        if (closing || !started) return
        closing = true
        updateInputFocus()
        performanceRun?.checkpoint(outcome)
        if (applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0)
            flushSession()
        // The native close path requests a normal exit and owns its timeout.
        Engine.stop()
    }
    private fun onGuestExit() {
        if (first) signal(intent, false)
        guestEnded = true
        closing = true
        updateInputFocus()
        stopMetric()
        performanceRun?.checkpoint("exit")
        stopService(Intent(this, KeepService::class.java))
        // Remove the game task before acknowledging native _exit. Never
        // remove the library or a different desktop task.
        if (!isFinishing) {
            if (isTaskRoot) finishAndRemoveTask() else finish()
        }
    }
    override fun onDestroy() {
        if (first && isFinishing) signal(intent, false)
        if (Engine.listener === this) Engine.listener = null
        if (::screen.isInitialized) getSystemService(InputManager::class.java).unregisterInputDeviceListener(this)
        if (isFinishing && !guestEnded && ::screen.isInitialized) {
            stopService(Intent(this, KeepService::class.java))
            if (started) closeGuest("user_exit")
            else android.os.Process.killProcess(android.os.Process.myPid())
        }
        super.onDestroy()
    }

    // ---- mặt vẽ ----
    override fun surfaceCreated(h: SurfaceHolder) {}
    override fun surfaceChanged(h: SurfaceHolder, format: Int, w: Int, hh: Int) {
        if (closing || isFinishing || w <= 0 || hh <= 0 || !h.surface.isValid) return
        requestRate(h.surface)
        updatePeriod()
        Engine.surface(h.surface)
        surfaceReady = true
        updateInputFocus()
        if (started) return
        Launch.surfaceSize(screen, w, hh)
        val exe = intent.getStringExtra(EXE) ?: return finish()
        started = true
        performanceRun = PerformanceReports.start(this, intent.getStringExtra(PerformanceReports.TITLE), exe, wide, high)
        Engine.hint(hint, period)
        val active = if (packageName == "com.vigil.pc" || packageName == "com.vigil.engine") try {
            PlaySession(Store.log(this), File(cacheDir, "last-guest.log").takeIf {
                applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0
            }, ::frame, ::onGuestExit)
        } catch (e: Exception) {
            started = false
            Toast.makeText(this, e.userText(), Toast.LENGTH_LONG).show()
            return finish()
        } else null
        session = active
        try { Store.lastRun(this).writeText(exe) } catch (_: java.io.IOException) { } // màn hình nền đọc để báo vì sao chương trình đóng
        // Debug-only fresh prefix for a single launch. Never rename the active C drive.
        val isolated = applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0 &&
            (android.system.Os.getenv("VIGIL_DIAG_FRESH") == "1" ||
                (packageName == "com.vigil.engine" && intent.getBooleanExtra("qaFreshPrefix", false)))
        val prefix = if (isolated) try {
            java.nio.file.Files.createTempDirectory(cacheDir.toPath(), "guest-test-").toFile()
        } catch (e: java.io.IOException) {
            android.util.Log.e("Vigil", "Cannot create test prefix", e)
            return finish()
        } else null
        val drive = GameDrive(intent.getIntExtra(DRIVE, 0))
        val root: File
        val tmp: File
        try {
            root = prefix?.resolve("c") ?: drive.root(filesDir)
            tmp = prefix?.resolve("tmp") ?: drive.tmp(cacheDir)
            if (prefix == null && drive.slot != 0 && android.system.Os.getenv("VIGIL_ROOT") != root.path)
                throw java.io.IOException("Drive changed during launch")
        } catch (e: Exception) {
            android.util.Log.e("Vigil", "Cannot open guest drive", e)
            Toast.makeText(this, e.userText(), Toast.LENGTH_LONG).show()
            return finish()
        }
        if (prefix != null) {
            if (!root.mkdir() || !tmp.mkdir()) return finish()
            android.system.Os.setenv("HOME", tmp.path, true)
            android.system.Os.setenv("TMPDIR", tmp.path, true)
            android.util.Log.i("Vigil", "Fresh guest prefix " + prefix.name)
        }
        val r = Engine.start(exe, intent.getStringArrayExtra(ARGS), root.path, tmp.path, active?.channel ?: Store.log(this).path, intent.getStringExtra(FLAGS) ?: "") // biến môi trường đã đặt trong App
        if (r == 0) startMetric() else { performanceRun?.checkpoint("start_failed", r); active?.flush(); Toast.makeText(this, EngineText.failure(r), Toast.LENGTH_LONG).show(); started = false; finish() }
    }
    override fun surfaceDestroyed(h: SurfaceHolder) {
        surfaceReady = false
        updateInputFocus()
        Engine.surface(null)
    }

    /** CPU đã vẽ lên mặt này nên Vulkan không nối được: ẩn rồi hiện lại để Android cấp mặt mới. */
    override fun renew() = runOnUiThread {
        screen.visibility = View.INVISIBLE
        screen.post { screen.visibility = View.VISIBLE }
    }

    // ---- rung: ưu tiên rung của chính tay cầm ----
    // XInputSetState may run on any guest thread. Never access the UI's slot table
    // there, and keep at most one outstanding callback per controller.
    private val ui = Handler(Looper.getMainLooper())
    private val pendingPower = java.util.concurrent.atomic.AtomicIntegerArray(IntArray(4) { -1 })
    private val motors = arrayOfNulls<Vibrator>(4)
    private val feedback = Array(4) { slot ->
        Runnable {
            val power = pendingPower.getAndSet(slot, -1)
            if (power >= 0 && inputFocus.active) applyRumble(slot, power)
        }
    }
    override fun rumble(pad: Int, low: Int, high: Int) {
        if (pad !in 0..3) return
        val power = (max(low, high) shr 8).coerceIn(0, 255)
        if (pendingPower.getAndSet(pad, power) == -1) ui.post(feedback[pad])
    }

    @Suppress("DEPRECATION")
    private fun applyRumble(slot: Int, power: Int) {
        if (power == 0) {
            motors[slot]?.cancel()
            motors[slot] = null
            return
        }
        val i = slots.indexOfValue(slot)
        val motor = if (i < 0) null else InputDevice.getDevice(slots.keyAt(i))?.vibrator?.takeIf { it.hasVibrator() }
        val use = motor ?: getSystemService(Vibrator::class.java) ?: return
        if (motors[slot] !== use) motors[slot]?.cancel()
        motors[slot] = use
        use.vibrate(VibrationEffect.createOneShot(1000, power))
    }
    private fun stopRumble() {
        for (slot in feedback.indices) {
            ui.removeCallbacks(feedback[slot])
            pendingPower.set(slot, -1)
            applyRumble(slot, 0)
        }
    }

    private fun hardwareMenu() {
        val devices = InputDevice.getDeviceIds().asSequence().mapNotNull { InputDevice.getDevice(it) }
            .filter { !it.isVirtual && it.isExternal }
        val keyboard = devices.any { it.supportsSource(InputDevice.SOURCE_KEYBOARD) &&
            it.keyboardType == InputDevice.KEYBOARD_TYPE_ALPHABETIC }
        val mouse = devices.any { it.supportsSource(InputDevice.SOURCE_MOUSE) ||
            it.supportsSource(InputDevice.SOURCE_MOUSE_RELATIVE) }
        fun status(on: Boolean) = if (on) Look.t("Đã kết nối", "Connected") else Look.t("Chưa thấy", "Not detected")
        val label = Look.t("Bàn phím", "Keyboard") + "  ·  " + status(keyboard) + "\n" +
            Look.t("Chuột", "Mouse") + "  ·  " + status(mouse)
        val mode = if (screen.capture) Look.t("Dùng con trỏ tự do", "Use free cursor")
                   else Look.t("Khóa chuột để xoay camera", "Capture mouse for camera control")
        GlassDialog(this).setTitle(Look.t("Bàn phím và chuột", "Keyboard and mouse"))
            .setMessage(label + "\n\n" + Look.t(
                "Cắm đầu thu USB qua OTG hoặc ghép đôi trong Bluetooth. Dùng nút Quay lại để đổi chế độ chuột.",
                "Connect a USB receiver via OTG or pair in Bluetooth settings. Press Back to switch mouse modes."))
            .setPositiveButton(mode) { _, _ ->
                screen.capture = !screen.capture
                Store.prefs(this).edit().putBoolean("mouseCapture", screen.capture).apply()
            }
            .setNeutralButton("Bluetooth") { _, _ ->
                try { startActivity(Intent(android.provider.Settings.ACTION_BLUETOOTH_SETTINGS)) }
                catch (_: android.content.ActivityNotFoundException) {
                    Toast.makeText(this, Look.t("Mở Bluetooth trong Cài đặt của máy", "Open Bluetooth in device settings"), Toast.LENGTH_SHORT).show()
                }
            }
            .setNegativeButton(Look.t("Đóng", "Close"), null).show()
    }
    // ---- menu ----
    @Deprecated("Legacy back handling enabled in manifest")
    override fun onBackPressed() {
        val tray = Engine.trayRows()?.toString(Charsets.UTF_8)?.lineSequence()?.mapNotNull { line ->
            val id = line.substringBefore('\t').toUIntOrNull() ?: return@mapNotNull null
            val title = line.substringAfter('\t', "").trim().take(64)
            id.toInt() to title.ifEmpty { Look.t("Ứng dụng", "Application") + " #$id" }
        }?.toList().orEmpty()
        val rows = arrayOf(
            Look.t("Bàn phím ảo", "On-screen keyboard"),
            Look.t("Nút ảo · ${mode.label}", "Touch controls · ${mode.label}"),
            if (drag) Look.t("Cảm ứng · Kéo để xoay góc nhìn", "Touch · Drag to look around") else Look.t("Cảm ứng · Chạm để di chuyển", "Touch · Tap to move"),
            "Vigil Metric · " + Store.metricLabels()[metricMode],
            if (hint) Look.t("Gợi ý hiệu năng · Bật ($hinted luồng)", "Performance hints on ($hinted threads)") else Look.t("Gợi ý hiệu năng · Tắt", "Performance hints off"),
            Look.t("Công tắc tối ưu đổi được ngay", "Change settings while playing"),
            Look.t("Ghi bảng tối ưu ra tệp", "Save optimization report"),
            Look.t("Bàn phím và chuột · Bluetooth / OTG", "Keyboard and mouse · Bluetooth / OTG"),
        ) + tray.map { Look.t("Khay hệ thống", "System tray") + " · " + it.second } +
            Look.t("Đóng chương trình", "Close program")
        GlassDialog(this).setItems(rows) { _, i ->
            when (i) {
                0 -> { screen.openKeyboard() }
                1 -> controls(PadView.Mode.entries[(mode.ordinal + 1) % PadView.Mode.entries.size])
                2 -> { drag = !drag; screen.drag = drag; screen.cancel() }
                3 -> chooseMetric()
                4 -> { hint = !hint; Engine.hint(hint, period) }
                5 -> liveOpts()
                6 -> report()
                7 -> hardwareMenu()
                rows.lastIndex -> closeGuest("user_exit")
                else -> tray.getOrNull(i - 8)?.let { (id, _) ->
                    if (!Engine.traySelect(id)) {
                        Toast.makeText(this, Look.t("Biểu tượng đã đóng", "Tray icon is no longer available"), Toast.LENGTH_SHORT).show()
                    }
                }
            }
        }.show()
    }
    private fun liveOpts() {
        val live = Engine.optList().filter { it.live }
        GlassDialog(this).setTitle(Look.t("Đổi và nhìn FPS", "Adjust settings and check FPS"))
            .setMultiChoiceItems(live.map { "${it.name}: ${it.what}" }.toTypedArray(), BooleanArray(live.size) { live[it].on }) { _, i, on -> Engine.optSet(live[i].name, on) }
            .setNegativeButton("FluidMotion") { _, _ ->
                GlassDialog(this).setTitle("Vigil FluidMotion")
                    .setSingleChoiceItems(arrayOf(Look.t("Tắt", "Off"), "2×"), Store.fluid(this) / 2) { dialog, level ->
                        Store.setFluid(this, 2 * level)
                        dialog.dismiss()
                    }
                    .setNeutralButton(Look.t("Dò chuyển động nhanh", "Fast motion search")) { _, _ ->
                        GlassDialog(this).setTitle(Look.t("Dò chuyển động nhanh", "Fast motion search"))
                            .setSingleChoiceItems(arrayOf(Look.t("Tắt", "Off"), Look.t("Bật", "On")),
                                if (Store.flow(this)) 1 else 0) { dialog, index ->
                                Store.setFlow(this, index == 1)
                                dialog.dismiss()
                            }.show()
                    }.show()
            }
            .setNeutralButton("Vigil RCAS") { _, _ ->
                GlassDialog(this).setTitle("Vigil RCAS")
                    .setSingleChoiceItems(arrayOf(Look.t("Tắt", "Off"), Look.t("Nhẹ", "Lite"), Look.t("Vừa", "Medium"), Look.t("Mạnh", "Ultra")), Store.sharpness(this)) { dialog, level ->
                        Store.setSharpness(this, level)
                        dialog.dismiss()
                    }.show()
            }
            .setPositiveButton(Look.t("Xong", "Done"), null).show()
    }
    private fun report() {
        val f = File(Store.results(this), "bang-${Store.stamp()}.txt")
        f.writeBytes(DeviceReport.device(this).toByteArray() + EngineText.report(Engine.optReport()?.toString(Charsets.UTF_8).orEmpty()).toByteArray())
        Toast.makeText(this, Look.t("Đã ghi ${f.name}", "Saved ${f.name}"), Toast.LENGTH_LONG).show()
    }

    // ---- tay cầm thật ----
    private val slots = SparseIntArray()         // mã thiết bị -> ghế 0..3
    private val pads = Array(4) { ControllerState(it, Engine::pad) }
    private val rightX = IntArray(4)
    private val rightY = IntArray(4)
    private val analogLeft = BooleanArray(4)
    private val analogRight = BooleanArray(4)
    private fun mapAxes(s: Int, device: InputDevice?) {
        fun has(axis: Int) = device?.getMotionRange(axis, InputDevice.SOURCE_JOYSTICK) != null
        val alt = !(has(MotionEvent.AXIS_Z) && has(MotionEvent.AXIS_RZ)) &&
            has(MotionEvent.AXIS_RX) && has(MotionEvent.AXIS_RY)
        rightX[s] = if (alt) MotionEvent.AXIS_RX else MotionEvent.AXIS_Z
        rightY[s] = if (alt) MotionEvent.AXIS_RY else MotionEvent.AXIS_RZ
        analogLeft[s] = has(MotionEvent.AXIS_LTRIGGER) || has(MotionEvent.AXIS_BRAKE)
        analogRight[s] = has(MotionEvent.AXIS_RTRIGGER) || has(MotionEvent.AXIS_GAS)
    }
    private fun slot(device: Int): Int {
        val had = slots.get(device, -1)
        if (had >= 0) return had
        val s = (0..3).firstOrNull { k -> (0 until slots.size()).none { slots.valueAt(it) == k } } ?: return -1
        slots.put(device, s)
        mapAxes(s, InputDevice.getDevice(device))
        pads[s].connected(true)
        return s
    }
    override fun onInputDeviceAdded(id: Int) {
        val d = InputDevice.getDevice(id) ?: return
        if (!d.isVirtual && (d.supportsSource(InputDevice.SOURCE_GAMEPAD) ||
                d.supportsSource(InputDevice.SOURCE_JOYSTICK))) slot(id)
    }
    override fun onInputDeviceChanged(id: Int) {
        val s = slots.get(id, -1)
        if (s >= 0) mapAxes(s, InputDevice.getDevice(id)) else onInputDeviceAdded(id)
    }
    override fun onInputDeviceRemoved(id: Int) {
        val s = slots.get(id, -1)
        if (s < 0) return
        slots.delete(id)
        pendingPower.set(s, -1)
        applyRumble(s, 0)
        pads[s].connected(false)
    }
    private fun padBit(key: Int) = when (key) { // XINPUT_GAMEPAD_*
        KeyEvent.KEYCODE_BUTTON_A -> 0x1000; KeyEvent.KEYCODE_BUTTON_B -> 0x2000; KeyEvent.KEYCODE_BUTTON_X -> 0x4000; KeyEvent.KEYCODE_BUTTON_Y -> 0x8000
        KeyEvent.KEYCODE_BUTTON_L1 -> 0x100; KeyEvent.KEYCODE_BUTTON_R1 -> 0x200; KeyEvent.KEYCODE_BUTTON_START -> 0x10; KeyEvent.KEYCODE_BUTTON_SELECT -> 0x20
        KeyEvent.KEYCODE_BUTTON_THUMBL -> 0x40; KeyEvent.KEYCODE_BUTTON_THUMBR -> 0x80; KeyEvent.KEYCODE_BUTTON_MODE -> 0x400
        else -> 0
    }
    override fun dispatchTouchEvent(e: MotionEvent): Boolean =
        !inputFocus.accepts(e.downTime) || super.dispatchTouchEvent(e)

    override fun dispatchGenericMotionEvent(e: MotionEvent): Boolean =
        !inputFocus.accepts(e.eventTime) || super.dispatchGenericMotionEvent(e)

    override fun dispatchKeyEvent(e: KeyEvent): Boolean {
        if (e.keyCode == KeyEvent.KEYCODE_BACK || e.keyCode == KeyEvent.KEYCODE_VOLUME_UP || e.keyCode == KeyEvent.KEYCODE_VOLUME_DOWN) return super.dispatchKeyEvent(e)
        if (!inputFocus.accepts(e.downTime)) return true
        val down = e.action == KeyEvent.ACTION_DOWN; val pad = e.isFromSource(InputDevice.SOURCE_GAMEPAD) || e.isFromSource(InputDevice.SOURCE_JOYSTICK)
        val bit = padBit(e.keyCode) or if (!pad) 0 else when (e.keyCode) { KeyEvent.KEYCODE_DPAD_UP -> 1; KeyEvent.KEYCODE_DPAD_DOWN -> 2; KeyEvent.KEYCODE_DPAD_LEFT -> 4; KeyEvent.KEYCODE_DPAD_RIGHT -> 8; else -> 0 }
        val trigger = when (e.keyCode) { KeyEvent.KEYCODE_BUTTON_L2 -> 4; KeyEvent.KEYCODE_BUTTON_R2 -> 5; else -> -1 }
        if (bit != 0 || trigger >= 0) {
            val s = slot(e.deviceId); if (s < 0) return true
            if (bit != 0) pads[s].button(bit, down)
            else if (!(if (trigger == 4) analogLeft[s] else analogRight[s])) pads[s].trigger(trigger == 4, down)
            return true
        }
        return screen.hardwareKey(e) || super.dispatchKeyEvent(e)
    }
    override fun onGenericMotionEvent(e: MotionEvent): Boolean {
        if (!e.isFromSource(InputDevice.SOURCE_JOYSTICK)) return super.onGenericMotionEvent(e)
        val s = slot(e.deviceId); if (s < 0) return true
        pads[s].motion(e.getAxisValue(MotionEvent.AXIS_X), e.getAxisValue(MotionEvent.AXIS_Y),
            e.getAxisValue(rightX[s]), e.getAxisValue(rightY[s]),
            max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE)),
            max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS)),
            e.getAxisValue(MotionEvent.AXIS_HAT_X), e.getAxisValue(MotionEvent.AXIS_HAT_Y))
        return true
    }
}
