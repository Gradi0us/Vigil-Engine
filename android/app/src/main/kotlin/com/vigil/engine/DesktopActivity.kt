package com.vigil.engine

import android.content.*
import android.view.Gravity
import android.view.View
import android.widget.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.theme.*
import com.vigil.engine.ui.shell.*
import com.vigil.engine.ui.apps.*
import java.io.File
import android.app.Activity
import android.os.Build
import android.os.Bundle
import android.view.KeyEvent
import android.view.SurfaceHolder
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager

@android.annotation.SuppressLint("ClickableViewAccessibility")
class DesktopActivity : Activity(), SurfaceHolder.Callback, Engine.Listener {
    companion object {
        internal const val WINDOW_TITLE = "com.vigil.engine.windowTitle"
        const val RUN = "run"                       // mở luôn EXE này
        private fun desktopPreset(c: Context) = Store.prefs(c).getInt("ban.co", 2).coerceIn(0, 2)
        /** Màn hình ảo cùng tỉ lệ với máy, chiều cao theo cỡ người dùng chọn. */
        fun size(c: Context, percent: Int = Store.renderRatio(Store.optString(c))): String {
            val base = Store.wide(c, intArrayOf(540, 640, 800)[desktopPreset(c)])
            return Store.renderSize(base, percent)
        }
    }

    internal lateinit var scene: Scene
        private set
    internal lateinit var shelf: ProgramShelf
        private set
    internal lateinit var apps: AppRegistry
        private set
    internal lateinit var screen: ScreenView
        private set
    internal lateinit var guests: GuestWindows
        private set
    internal lateinit var paper: Wallpaper
        private set
    private lateinit var box: FrameLayout
    internal var wide = 1280
        private set
    internal var high = 640
        private set
    internal var open = false
        private set
    private var shown = false
    private var listening = false
    private var openingProgram = false
    private val departure = GameDeparture(this, ::quiet)
    private val launch = HomeLaunch()
    private val shortcut = PinnedGame()
    private var entry = false
    private var welcome = false
    private var environment: EnvironmentUi? = null
    private val plug = object : BroadcastReceiver() {
        override fun onReceive(c: Context?, i: Intent?) { apps.storageChanged() }
    }
    internal fun toast(s: String) {
        if (shown && ::apps.isInitialized && box.width > 0) apps.notifyUser(s)
        else Toast.makeText(this, s, Toast.LENGTH_LONG).show()
    }
    internal fun loadCover(p: Program) = shelf.loadCover(p)
    internal fun deskIdle() = guests.idle && !openingProgram && !intent.hasExtra(RUN) && Engine.deskAlive() == 0

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        if (state != null || intent.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0) {
            intent.removeExtra(RUN)
        }
        receiveEntry(intent, state != null)
        openingProgram = intent.hasExtra(RUN)
        Look.initLanguage(this)
        shelf = ProgramShelf(this, state)
        Engine.listener = this
        Regex("(\\d+)x(\\d+)").matchEntire(android.system.Os.getenv("VIGIL_SCREEN") ?: size(this))?.let { wide = it.groupValues[1].toInt(); high = it.groupValues[2].toInt() }
        window.attributes = window.attributes.apply { layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES }

        window.setBackgroundDrawable(null)
        box = DesktopRoot(this)
        scene = Scene(box)
        screen = ScreenView(this, wide, high)
        screen.visibility = View.INVISIBLE
        screen.holder.addCallback(this)
        box.addView(screen, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER))
        val touch = View(this)
        box.addView(touch, -1, -1)
        paper = Wallpaper(this, box)
        guests = GuestWindows(this, box)
        touch.setOnTouchListener { _, event -> guests.touch(event) }
        apps = AppRegistry(this, box)
        setContentView(box)
        val fresh = state == null && intent.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY == 0
        welcome = fresh && !openingProgram && !shortcut.pending && !apps.hasHost
        if (openingProgram) screen.visibility = View.VISIBLE
        else apps.start(state == null)
    }
    override fun onSaveInstanceState(out: Bundle) {
        super.onSaveInstanceState(out)
        shelf.library.save(out)
        if (shown) apps.remember()
        shelf.place.save(out)
        out.putBoolean("libraryOpen", shelf.place.page == "library")
        departure.saved()
    }
    @Deprecated("Activity result")
    override fun onActivityResult(code: Int, result: Int, data: Intent?) {
        super.onActivityResult(code, result, data)
        if (result == RESULT_OK) {
            val uri = data?.data ?: data?.clipData?.takeIf { it.itemCount > 0 }?.getItemAt(0)?.uri
            if (uri == null) toast(t("Trình chọn không trả về đường dẫn", "Picker returned no location"))
            else shelf.library.result(code, uri)
        }
    }

    override fun surfaceCreated(h: SurfaceHolder) {}
    override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, k: Int) {
        Engine.surface(h.surface)
        if (open) return
        android.system.Os.setenv("VIGIL_KHUNG", "${apps.safe.windowTop * high / maxOf(1, k)}", true) // chừa thanh menu, cửa sổ dùng khung sáng
        val r = Engine.deskOpen(Store.root(this).path, Store.tmp(this).path, File(Store.results(this), "nhat-ky-ban.txt").path)
        if (r != 0 && r != -1) { guests.cancelPending(); screen.visibility = View.INVISIBLE; toast("Windows: " + EngineText.failure(r)); return }
        open = true
        try { startForegroundService(Intent(this, DeskKeep::class.java)) } catch (_: IllegalStateException) { }
        paper.papered()

        guests.connected()
        openRequestedWindow(intent)
    }
    override fun surfaceDestroyed(h: SurfaceHolder) = Engine.surface(null)
    override fun rumble(pad: Int, low: Int, high: Int) {}
    override fun renew() {}

    internal fun run(p: Program, forced: Boolean? = null, fromShortcut: Boolean = false, origin: android.graphics.RectF? = null) {
        if (departure.leaving || isDestroyed || isFinishing) return
        if (!p.exe.canRead()) { toast(t("Không đọc được ${p.exe.name}", "Cannot read ${p.exe.name}")); return }
        val drive = try { GameDrive.read(filesDir, p.exe) }
            catch (e: Exception) { toast(e.userText()); return }
        if (!fromShortcut && drive.slot != 0 && forced == false) {
            toast(t("Game dùng PC riêng. Mở toàn màn hình hoặc chọn PC chung để mở cửa sổ.",
                "This game uses a private PC. Open full screen or choose Shared PC for windowed play."))
            return
        }
        val ticket = launch.begin() ?: return
        val mode = if (drive.slot != 0) true else forced
        fun recover() {
            if (!shown || isDestroyed || listening || departure.leaving) return
            listen()
            shelf.reload()
        }
        if (mode != false) {
            apps.remember()
            quiet()
        }
        fun abort() {
            if (!launch.pending(ticket)) return
            launch.clear(ticket)
            environment = null
            recover()
        }
        val ui = EnvironmentUi(this, { !isDestroyed && launch.pending(ticket) }, ::abort)
        environment = ui
        ui.open(p, drive) { ready ->
            ui.work({
                val prefs = Store.prefs(this)
                val key = "man." + p.exe.path
                mode ?: if (prefs.contains(key)) prefs.getBoolean(key, false) else p.library || usesGpu(p.exe)
            }) { full ->
                if (!shown || !launch.claim(ticket)) return@work
                launch.clear(ticket)
                environment = null
                if (packageName == "com.vigil.pc" && departure.resumeGameIfRunning()) {
                    recover()
                    return@work
                }
                if (full) {
                    if (!deskIdle()) {
                        recover()
                        departure.blocked()
                    } else { alone(ready, p.exe.path); recover() }
                } else {
                    recover()
                    guests.launch(ready, p, origin)
                }
            }
        }
    }

    private fun alone(p: Program, original: String) {
        try {
            val intent = Launch.intent(this, p.exe, p.args, p.driverMask, driveSlot = p.driveSlot)
            if (PerformanceReports.enabled(this)) intent.putExtra(PerformanceReports.TITLE, p.name)
            apps.remember()
            if (departure.launch(intent)) { shelf.played(original); return }
            departure.blocked()
        } catch (e: Exception) { toast(e.userText()) }
    }

    override fun onPause() {
        shortcut.take()
        environment?.closePrompt()
        environment = null
        launch.clear()
        screen.releaseHardware()
        super.onPause()
    }

    override fun dispatchKeyEvent(e: KeyEvent): Boolean {
        if (::apps.isInitialized && apps.keys(e)) return true
        if (open && !apps.blocked && e.keyCode != KeyEvent.KEYCODE_BACK && e.keyCode != KeyEvent.KEYCODE_VOLUME_UP &&
            e.keyCode != KeyEvent.KEYCODE_VOLUME_DOWN && screen.hardwareKey(e)) return true
        return super.dispatchKeyEvent(e)
    }
    @Deprecated("Legacy back handling enabled in manifest")
    override fun onBackPressed() {
        if (!apps.back()) moveTaskToBack(true)
    }
    @Suppress("DEPRECATION")
    override fun onWindowFocusChanged(has: Boolean) {
        super.onWindowFocusChanged(has)
        if (!has) return
        if (Build.VERSION.SDK_INT >= 30) { window.setDecorFitsSystemWindows(false); window.insetsController?.apply { hide(WindowInsets.Type.systemBars()); systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE } }
        else { window.decorView.systemUiVisibility = View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or View.SYSTEM_UI_FLAG_LAYOUT_STABLE or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION }
    }
    override fun onNewIntent(i: Intent?) {
        super.onNewIntent(i)
        if (i == null) return
        receiveEntry(i, false)
        if (i.hasExtra(RUN)) {
            openingProgram = true
            openRequestedWindow(i)
        }
    }
    private fun receiveEntry(request: Intent, restored: Boolean) {
        val history = request.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0
        val pinned = shortcut.offer(request.action, restored, history)
        entry = packageName == "com.vigil.pc" && !restored && !history &&
            (pinned || request.action == Intent.ACTION_MAIN)
        if (pinned) welcome = false
    }

    internal fun libraryScanned(success: Boolean) {
        val key = shortcut.take() ?: return
        if (!success || !shown || isFinishing || departure.leaving) return
        val game = PinnedGame.target(this, key, shelf.programs)
        if (game == null) {
            apps.open("library")
            toast(t("Không tìm thấy game. Kiểm tra ổ lưu trữ hoặc ghim lại từ kho.",
                "Game unavailable. Check storage or pin it again from the library."))
            return
        }
        val running = guests.wins.firstOrNull { guests.owner(it)?.exe == game.exe }
        if (running != null) guests.raise(running)
        else {
            val prefs = Store.prefs(this)
            val full = prefs.getBoolean("man." + game.exe.path, true)
            run(game, full, fromShortcut = true)
        }
    }

    private fun openRequestedWindow(request: Intent) {
        val path = request.getStringExtra(RUN)
        request.removeExtra(RUN)
        val exe = path?.let(::File) ?: return
        if (request.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0) return
        val title = request.getStringExtra(WINDOW_TITLE) ?: Programs.tidy(exe.nameWithoutExtension)
        val args = request.getStringArrayExtra(PlayActivity.ARGS).orEmpty().toList()
        run(Program(title, exe, args), false)
    }

    private fun quiet() {
        if (!listening) return
        listening = false
        unregisterReceiver(plug)
        apps.pause()
        guests.pause()
        paper.quiet()
        shelf.stop()
    }

    private fun listen() {
        if (listening || !shown || isDestroyed || departure.leaving) return
        listening = true
        shelf.start()
        guests.resume()
        apps.resume()
        registerReceiver(plug, IntentFilter(android.hardware.usb.UsbManager.ACTION_USB_DEVICE_ATTACHED).apply {
            addAction(android.hardware.usb.UsbManager.ACTION_USB_DEVICE_DETACHED)
        })
        registerReceiver(plug, IntentFilter(Intent.ACTION_MEDIA_MOUNTED).apply {
            addAction(Intent.ACTION_MEDIA_REMOVED)
            addAction(Intent.ACTION_MEDIA_UNMOUNTED)
            addAction(Intent.ACTION_MEDIA_BAD_REMOVAL)
            addDataScheme("file")
        })

        paper.start()
        paper.peek()
    }
    override fun onStart() {
        super.onStart()
        departure.start()
        shown = true
        listen()
    }

    override fun onResume() {
        super.onResume()
        if (departure.resume() && !gameRunning()) toast(t("Game đã đóng trước khi hiện hình.", "The game closed before its first frame."))
        val explicitLaunch = openingProgram || shortcut.pending
        openingProgram = false
        val resume = entry
        entry = false
        if (resume && departure.resumeGameIfRunning()) {
            shortcut.take()
            welcome = false
            if (departure.leaving) return
        }
        listen()
        if (welcome) {
            welcome = false
            shelf.library.welcome()
        }
        shelf.reload()
        shelf.worker.execute {
            explainGameExit(explicitLaunch)
            PerformanceReports.flushIfPending(this)
        }
    }
    override fun onStop() {
        shown = false
        apps.remember()
        quiet()
        guests.release()
        apps.release()
        paper.release()
        shelf.release()
        super.onStop()
        departure.stop()
    }
    @Suppress("DEPRECATION")
    override fun onTrimMemory(level: Int) {
        super.onTrimMemory(level)
        if (!::shelf.isInitialized) return
        if (level >= TRIM_MEMORY_RUNNING_LOW) {
            shelf.trim()
            guests.trim()
        }
    }
    override fun onDestroy() {
        if (Engine.listener === this) Engine.listener = null
        quiet()
        guests.destroy()
        departure.destroy()
        shelf.library.destroy()
        if (isFinishing) {
            stopService(Intent(this, DeskKeep::class.java))
            Engine.deskEnd()
        }
        super.onDestroy()
    }
}
