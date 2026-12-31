package com.vigil.engine.ui.shell

import com.vigil.engine.*
import android.content.*
import android.graphics.Bitmap
import android.graphics.RectF
import android.view.Gravity
import android.view.View
import android.widget.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.glass.*
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.*
import com.vigil.engine.ui.apps.*
import java.io.File
import android.app.PendingIntent
import android.view.KeyEvent
import android.view.inputmethod.InputMethodManager
import com.vigil.engine.ui.apps.settings.SettingsApp
import com.vigil.engine.ui.apps.settings.SettingsScope

internal class AppRegistry(val a: DesktopActivity, val root: FrameLayout) :
    SharedPreferences.OnSharedPreferenceChangeListener {
    private val shelf get() = a.shelf
    private val guests get() = a.guests
    private val prefs = Store.prefs(a)
    private val overlay = DesktopOverlays<View> { a.screen.releaseHardware() }
    private val windows = BackdropSource(a)
    val behind = StackBackdrop(a.paper.behind, windows)
    val dock = Dock(a, this)
    val wm = WindowManager(windows, a.paper.behind, dock::anchor)
    private val library = LibraryApp(a)
    private val files = FilesApp(a)
    private val launcher = AppsApp(a)
    private val settings = settingsApp(null)
    val own = listOf(launcher, files, library, settings)
    var safe = SafeArea.calculate(a.resources.displayMetrics.density)
        private set
    val bar = MenuBar(a, this)
    private val control = ControlCenter(a, this)
    private var notice: Notice? = null
    private val dismissNotice = Runnable { notice?.dismiss() }
    private val host by lazy {
        @Suppress("DEPRECATION")
        a.packageManager.queryIntentActivities(Intent("com.vigil.engine.HOST").setPackage(a.packageName), 0)
            .firstOrNull()?.activityInfo?.let { ComponentName(it.packageName, it.name) }
    }
    val hasHost get() = host != null
    val front get() = wm.front
    val blocked get() = overlay.visible || windows.childCount > 1 || front != null
    private var running = false
    private var lastPalette = Ui.colors(a)
    private var language = Look.vi()

    init {
        root.clipChildren = false
        root.clipToPadding = false
        windows.clipChildren = false
        windows.clipToPadding = false
        root.addView(windows, -1, -1)
        root.addView(bar, -1, Ui.px(a, Dim.MENU_BAR_HIT))
        root.addView(dock, FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM))
        root.addView(dock.grip, FrameLayout.LayoutParams(Ui.px(a, 88), Ui.px(a, Dim.HIT),
            Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL))
        wm.onChange = ::changed
        wm.onPlacement = ::placementChanged
        a.screen.addOnLayoutChangeListener { _, l, t, r, b, ol, ot, or, ob ->
            if (l != ol || t != ot || r != or || b != ob) guests.screenChanged()
        }
        root.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> positionNotice() }
        insets(safe)
    }

    fun insets(value: SafeArea) {
        safe = value
        bar.insets(value)
        dock.insets(value)
        control.insets(value)
        dockSizeChanged()
        positionNotice()
        guests.insets(value)
    }

    fun dockSizeChanged() {
        wm.insets(safe, dock.glassHeight)
        a.paper.insets(safe, if (dock.hidden) 0 else dock.glassHeight)
    }

    fun placementChanged() {
        val visible = wm.visibleWindows() + guests.settled
        dock.windowsChanged(visible)
        a.paper.windowsChanged(visible)
    }

    fun notifyUser(message: String) {
        root.removeCallbacks(dismissNotice)
        notice?.let { root.removeView(it) }
        val view = Notice(a, front?.name ?: "Vigil", message, behind)
        notice = view
        view.onDismiss = { if (notice === view) notice = null }
        view.show(root)
        positionNotice()
        val manager = a.getSystemService(android.view.accessibility.AccessibilityManager::class.java)
        val flags = android.view.accessibility.AccessibilityManager.FLAG_CONTENT_TEXT or
            android.view.accessibility.AccessibilityManager.FLAG_CONTENT_CONTROLS
        root.postDelayed(dismissNotice, manager.getRecommendedTimeoutMillis(4000, flags).toLong())
    }

    private fun positionNotice() {
        val view = notice ?: return
        val lp = view.layoutParams as FrameLayout.LayoutParams
        val w = minOf(Ui.px(a, Dim.SIDEBAR * 1.7f), root.width - safe.windowLeft - safe.windowRight)
        if (w <= 0 || lp.width == w && lp.marginEnd == safe.windowRight && lp.topMargin == safe.windowTop &&
            lp.bottomMargin == safe.windowBottom) return
        lp.width = w
        lp.topMargin = safe.windowTop
        lp.marginEnd = safe.windowRight
        lp.bottomMargin = safe.windowBottom
        view.layoutParams = lp
    }

    fun start(fresh: Boolean) {
        val place = shelf.place
        when (if (fresh) "library" else place.page) {
            "files" -> openFiles(File(place.detail.ifEmpty { Store.root(a).path }))
            "library" -> {
                open("library")
                if (!Ui.startDesktop(a)) root.post {
                    if (library.alive && front === library) library.host.zoom()
                }
            }
            "start", "settings" -> open(place.page)
        }
    }
    fun remember() {
        val place = shelf.place
        val active = front
        place.page = active?.id.orEmpty()
        place.detail = (active as? DesktopApp)?.detail.orEmpty()
        if (active is DesktopApp) active.capture()?.let { place.mark = it }
        else if (active == null) place.mark = null
    }
    fun open(id: String) {
        if (dock.pinned) dock.unpin()
        val app = own.firstOrNull { it.id == id } ?: return
        if (wm.list.any { it.id == id }) wm.restore(id) else wm.open(app, dock.anchor(id))
    }
    fun openFiles(folder: File) {
        files.navigate(folder)
        open("files")
    }
    fun trash() = openFiles(files.trash)
    fun trashMenu() = files.trashMenu()
    fun search() { open("start"); launcher.find() }
    fun host(page: String) {
        val to = host ?: return
        try {
            a.startActivity(Intent().setComponent(to).putExtra("screen", page)
                .addFlags(Intent.FLAG_ACTIVITY_NO_ANIMATION or Intent.FLAG_ACTIVITY_SINGLE_TOP))
        } catch (e: RuntimeException) { a.toast(e.userText()) }
    }

    private fun settingsApp(game: Program?) = SettingsWindow(game, SettingsApp(SettingsScope(
        { power(true) }, { shelf.library.storage(it) }, ::openFiles, game?.exe, ::theme
    )))
    private class SettingsWindow(val game: Program?, private val delegate: SettingsApp) : VigilApp by delegate {
        override val id = game?.let { "settings:" + it.exe.path } ?: "settings"
        override val name get() = game?.name ?: delegate.name
        var content: View? = null
        override fun view(host: WindowHost) = delegate.view(host).also { content = it }
        override fun closed() { content = null; delegate.closed() }
    }
    fun snapshot(app: VigilApp): Bitmap? = when (app) {
        is DesktopApp -> app.snapshot()
        is SettingsWindow -> app.content?.let(::previewOf)
        else -> null
    }
    fun settings(p: Program) {
        val app = settingsApp(p)
        wm.open(app, dock.anchor(p.exe.path) ?: dock.anchor("settings"))
    }
    fun storageChanged() {
        files.storageChanged()
        shelf.reload()
        wm.list.filter { it is SettingsWindow }.forEach { it.shown() }
    }

    fun programMenu(p: Program): List<MenuItem> {
        val key = p.exe.path
        val fav = key in shelf.order.favorites
        fun launch(full: Boolean) {
            prefs.edit().putBoolean("man.$key", full).apply()
            a.run(p, full)
        }
        return listOf(
            MenuItem(t("Mở trong cửa sổ", "Open in a window"), Icon.WINDOWS) { launch(false) },
            MenuItem(t("Mở toàn màn hình", "Open full screen"), Icon.PLAY) { launch(true) },
            MenuItem(t("Thông tin game", "Game info"), Icon.INFO) { open("library"); library.info(p) },
            MenuItem(t("Cấu hình game", "Game settings"), Icon.GEAR) { settings(p) },
            MenuItem(t("Quản lý game", "Manage game"), Icon.WRENCH) { shelf.library.manage(p) },
            MenuItem(t("Tới thư mục", "Show folder"), Icon.FOLDER) { openFiles(p.exe.parentFile ?: Store.root(a)) },
            MenuItem(t("Yêu thích", "Favorite"), Icon.STAR, fav) {
                if (fav) shelf.order.favorites.remove(key) else shelf.order.favorites.add(key)
                shelf.saveOrder()
            },
            MenuItem(t("Ghim ra màn hình Android", "Pin to Android home screen"), Icon.PLUS) { shelf.pinShortcut(p) },
            pinItem(p)
        )
    }
    fun pinItem(p: Program): MenuItem {
        val pins = shelf.order.pins
        val key = p.exe.path
        val pinned = key in pins
        return MenuItem(if (pinned) t("Bỏ ghim", "Unpin") else t("Ghim vào Dock", "Pin to Dock"), Icon.DOCK) {
            if (pinned) pins.remove(key) else pins.add(key)
            shelf.saveOrder()
        }
    }
    fun popup(button: View, items: List<MenuItem>): MenuPopup {
        val menu = MenuPopup(a, items, behind)
        track(menu)
        menu.show(button)
        return menu
    }
    fun track(v: View) {
        v.addOnAttachStateChangeListener(object : View.OnAttachStateChangeListener {
            override fun onViewAttachedToWindow(v: View) {
                overlay.menu = v
                a.paper.peek()
            }
            override fun onViewDetachedFromWindow(v: View) {
                if (overlay.menu === v) overlay.menu = null
                v.removeOnAttachStateChangeListener(this)
            }
        })
    }
    fun controls(button: View) = control.toggle(button)
    fun keyboard() {
        val input = a.currentFocus as? EditText
        if (input == null && guests.front == null) { search(); return }
        val target = input ?: return a.screen.openKeyboard()
        target.requestFocus()
        a.getSystemService(InputMethodManager::class.java).showSoftInput(target, 0)
    }
    fun overview() {
        if (wm.list.isEmpty() && guests.wins.isEmpty()) {
            a.toast(t("Chưa có cửa sổ nào", "No open windows"))
            return
        }
        a.screen.releaseHardware()
        wm.overview(guests.wins.map { w ->
            GuestCard(w.title, guests.area(w), guests.picture(w) ?: guests.look(w),
                { guests.raise(w) }, { guests.close(w) })
        })
    }
    fun guestFront(rect: RectF) {
        wm.guestFront(rect)
    }
    fun changed() {
        overlay.sheet = if (front == null) null else windows
        if (!running) return
        wm.list.filterIsInstance<DesktopApp>().forEach { if (it.alive) it.side.active = it === front }
        bar.refresh()
        placementChanged()
        dock.refresh()
        a.paper.peek()
    }
    fun refresh() {
        if (!running) return
        a.paper.refresh()
        wm.list.filterIsInstance<DesktopApp>().forEach { it.refresh() }
        changed()
    }
    private fun theme() {
        Look.initLanguage(a)
        language = Look.vi()
        lastPalette = Ui.colors(a)
        shelf.trim()
        wm.list.filterIsInstance<DesktopApp>().forEach { it.rebuild() }
        if (a.open) try { a.startForegroundService(Intent(a, DeskKeep::class.java)) } catch (_: IllegalStateException) {}
        a.paper.refresh()
        bar.rebuild()
        changed()
    }
    override fun onSharedPreferenceChanged(p: SharedPreferences, key: String?) {
        when (key) {
            Ui.MODE, Ui.ACCENT -> theme()
            Ui.DOCK_SIZE, Ui.DOCK_ZOOM, Ui.DOCK_HIDE, Ui.CALM -> dock.refresh()
            Ui.GLASS -> a.paper.peek()
        }
    }
    fun resume() {
        running = true
        prefs.registerOnSharedPreferenceChangeListener(this)
        if (lastPalette !== Ui.colors(a) || language != Look.vi()) theme()
        bar.resume()
        files.storageChanged()
        changed()
    }
    fun pause() {
        running = false
        root.removeCallbacks(dismissNotice)
        notice?.let { root.removeView(it) }
        notice = null
        prefs.unregisterOnSharedPreferenceChangeListener(this)
        (overlay.menu as? MenuPopup)?.dismiss()
        bar.pause()
        dock.pause()
        control.dismiss()
    }
    fun release() {
        dock.release()
        wm.list.filterIsInstance<DesktopApp>().forEach { it.release() }
    }
    fun keys(e: KeyEvent): Boolean {
        if (overlay.menu is MenuPopup) return false
        if (control.visible && e.keyCode == KeyEvent.KEYCODE_ESCAPE) {
            if (e.action == KeyEvent.ACTION_DOWN) control.dismiss()
            return true
        }
        if (control.visible) return false
        if (e.keyCode == KeyEvent.KEYCODE_META_LEFT) {
            if (e.action == KeyEvent.ACTION_UP) open("start")
            return true
        }
        return overlay.menu == null && wm.key(e)
    }
    fun back(): Boolean {
        val menu = overlay.menu
        when {
            menu is MenuPopup -> menu.dismiss()
            control.visible -> control.dismiss()
            wm.back() -> return true
            front != null -> wm.close(front!!.id)
            dock.hidden -> dock.reveal()
            dock.pinned -> dock.unpin()
            guests.wins.isNotEmpty() -> overview()
            else -> return false
        }
        return true
    }
    fun about() {
        val m = android.app.ActivityManager.MemoryInfo()
        a.getSystemService(android.app.ActivityManager::class.java).getMemoryInfo(m)
        val memory = android.text.format.Formatter.formatFileSize(a, m.totalMem)
        GlassDialog(a).setTitle(t("Về máy này", "About this PC"))
            .setMessage("Vigil PC · ${android.os.Build.MODEL}\nAndroid ${android.os.Build.VERSION.RELEASE} · $memory RAM\n${a.wide} × ${a.high}")
            .setPositiveButton(t("Đóng", "Close"), null).show()
    }
    fun power(restart: Boolean) {
        val title = if (restart) t("Khởi động lại PC", "Restart PC") else t("Tắt PC", "Shut down PC")
        GlassDialog(a).setTitle(title)
            .setMessage(t("Đóng mọi cửa sổ? Dữ liệu chưa lưu sẽ mất.", "Close all windows? Unsaved changes will be lost."))
            .setNegativeButton(t("Hủy", "Cancel"), null)
            .setPositiveButton(title) { _, _ ->
                if (GameDeparture.fileWrites > 0) {
                    a.toast(t("Chờ thao tác tệp hoàn tất.", "Wait for file operations to finish."))
                } else try {
                    if (restart) {
                        val intent = Launch.desktop(a, null).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                        val pending = PendingIntent.getActivity(a, 0, intent, PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_CANCEL_CURRENT)
                        a.getSystemService(android.app.AlarmManager::class.java).set(
                            android.app.AlarmManager.ELAPSED_REALTIME, android.os.SystemClock.elapsedRealtime() + 750, pending)
                    }
                    a.finishAndRemoveTask()
                } catch (e: Exception) { a.toast(e.userText()) }
            }.show()
    }
}
