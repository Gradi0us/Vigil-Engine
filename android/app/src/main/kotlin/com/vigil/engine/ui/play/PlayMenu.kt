package com.vigil.engine.ui.play

import android.app.Activity
import android.app.Dialog
import android.content.ActivityNotFoundException
import android.content.Intent
import android.graphics.Color
import android.graphics.drawable.ColorDrawable
import android.os.Build
import android.provider.Settings
import android.view.Gravity
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.RoundedCorner
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.Toast
import com.vigil.engine.Engine
import com.vigil.engine.Look.t
import com.vigil.engine.PadView
import com.vigil.engine.PerformanceReports
import com.vigil.engine.PlayActivity
import com.vigil.engine.Store
import com.vigil.engine.ui.kit.Icon
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui

/** Cửa sổ riêng để hệ thống chuyển tiêu điểm và nhả chuột đang bị game giữ. */
internal class PlayMenu(
    private val host: Activity,
    private val mode: PadView.Mode,
    private val drag: Boolean,
    private val metricMode: Int,
    private val hint: Boolean,
    private val threads: Int,
    private val capture: Boolean,
    private val keyboard: () -> Unit,
    private val nextPad: () -> Unit,
    private val toggleDrag: () -> Unit,
    private val metric: (Int) -> Unit,
    private val toggleHint: () -> Unit,
    private val report: () -> Unit,
    private val toggleCapture: () -> Unit,
    private val exit: () -> Unit
) : Dialog(host, android.R.style.Theme_Material_NoActionBar_Fullscreen) {
    private val root = FrameLayout(context)
    private val title = gameTitle(host.intent.getStringExtra(PerformanceReports.TITLE),
        host.intent.getStringExtra(PlayActivity.EXE).orEmpty(), t("Chương trình", "Program"))
    private val tray = trayItems(Engine.trayRows()?.toString(Charsets.UTF_8).orEmpty(),
        t("Ứng dụng", "Application"))
    private val off = t("Tắt", "Off")
    private val on = t("Bật", "On")
    private val flowTitle = t("Dò chuyển động nhanh", "Fast motion search")
    private val devicesTitle = t("Bàn phím và chuột", "Keyboard and mouse")
    private val liveTitle = t("Tối ưu khi chơi", "Live settings")
    private val trayTitle = t("Khay hệ thống", "System tray")
    private var content: MenuPanel.() -> Unit = { home() }
    private var back: () -> Unit = ::dismiss
    private val backKey = MenuBackKey()
    private var stick = 0

    init {
        val w = requireNotNull(window)
        w.setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
        w.clearFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND)
        w.setWindowAnimations(0)
        w.attributes = w.attributes.apply {
            layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
        }
        if (Build.VERSION.SDK_INT >= 30) {
            @Suppress("DEPRECATION")
            w.setDecorFitsSystemWindows(false)
            w.decorView // tạo decor trước, insetsController cần nó
            w.insetsController?.apply {
                hide(WindowInsets.Type.systemBars())
                systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            }
        } else @Suppress("DEPRECATION") {
            w.decorView.systemUiVisibility = host.window.decorView.systemUiVisibility
        }
        root.setBackgroundColor(Ui.colors(context).scrim)
        root.setOnClickListener { dismiss() }
        root.isFocusable = false
        root.importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
        root.setOnApplyWindowInsetsListener { _, insets ->
            safeArea(insets)
            insets
        }
        root.addOnLayoutChangeListener { _, l, t, r, b, ol, ot, or, ob ->
            if (r - l != or - ol || b - t != ob - ot) root.post { render() } // thêm View giữa lượt layout sẽ không được đo
        }
        setContentView(root)
        w.setLayout(-1, -1)
    }

    @Suppress("DEPRECATION")
    private fun safeArea(insets: WindowInsets) {
        val cut = insets.displayCutout
        val bars = if (Build.VERSION.SDK_INT >= 30) insets.getInsets(WindowInsets.Type.systemBars())
            else android.graphics.Insets.of(insets.systemWindowInsetLeft, insets.systemWindowInsetTop,
                insets.systemWindowInsetRight, insets.systemWindowInsetBottom)
        val edge = Ui.px(context, Dim.GAP)
        fun radius(position: Int) = if (Build.VERSION.SDK_INT >= 31)
            insets.getRoundedCorner(position)?.radius ?: 0 else 0
        val left = maxOf(edge, bars.left, cut?.safeInsetLeft ?: 0,
            radius(RoundedCorner.POSITION_TOP_LEFT), radius(RoundedCorner.POSITION_BOTTOM_LEFT))
        val right = maxOf(edge, bars.right, cut?.safeInsetRight ?: 0,
            radius(RoundedCorner.POSITION_TOP_RIGHT), radius(RoundedCorner.POSITION_BOTTOM_RIGHT))
        val top = maxOf(edge, bars.top, cut?.safeInsetTop ?: 0)
        val bottom = maxOf(edge, bars.bottom, cut?.safeInsetBottom ?: 0,
            insets.mandatorySystemGestureInsets.bottom)
        if (root.paddingLeft == left && root.paddingRight == right &&
            root.paddingTop == top && root.paddingBottom == bottom) return
        root.setPadding(left, top, right, bottom)
        render()
    }

    private fun render() {
        val width = root.width - root.paddingLeft - root.paddingRight
        val height = root.height - root.paddingTop - root.paddingBottom
        if (width <= 0 || height <= 0) return
        val size = MenuLayout(width, height, context.resources.displayMetrics.density)
        val panel = MenuPanel(context, size)
        content(panel)
        panel.footer(::dismiss) { finish(exit) }
        val previous = currentFocus?.tag
        root.removeAllViews()
        root.addView(panel, FrameLayout.LayoutParams(size.panelWidth, size.panelHeight, Gravity.CENTER))
        if (!root.isInTouchMode) {
            val target = previous?.let { panel.findViewWithTag<View>(it) }
            if (target?.requestFocus() != true) panel.requestFocus(View.FOCUS_FORWARD)
        }
    }

    private fun page(parent: () -> Unit = ::mainPage, body: MenuPanel.() -> Unit) {
        back = parent
        content = body
        render()
    }

    private fun mainPage() = page(::dismiss) { home() }

    private fun finish(action: () -> Unit) {
        if (!isShowing) return
        dismiss()
        action()
    }

    private fun MenuPanel.home() {
        header(title)
        val pad = when (mode) {
            PadView.Mode.NONE -> off
            PadView.Mode.PAD -> on
            PadView.Mode.KEYS -> t("Phím và chuột", "Keys & mouse")
        }
        val fluid = Store.fluid(host) == 2
        tiles(
            tile(Icon.BOLT, t("Hiệu năng cao", "High performance"),
                if (hint) t("Bật · $threads luồng", "On · $threads threads") else off, hint) { finish(toggleHint) },
            tile(Icon.GAUGE, "Vigil Metric", Store.metricLabels()[metricMode], metricMode != 0) {
                choices("Vigil Metric", Store.metricLabels(), metricMode, metric)
            },
            tile(Icon.FRAMES, "FluidMotion", if (fluid) "2×" else off, fluid) { fluidPage() },
            tile(Icon.GAMEPAD, t("Tay cầm ảo", "Virtual gamepad"), pad, mode != PadView.Mode.NONE) {
                finish(nextPad)
            }
        )
        val touch = if (drag) t("Kéo để xoay góc nhìn", "Drag to look around")
            else t("Chạm để di chuyển", "Tap to move")
        group(
            pair(item(Icon.KEYBOARD, t("Bàn phím ảo", "On-screen keyboard")) { finish(keyboard) },
                item(Icon.MOUSE, t("Cảm ứng", "Touch") + " · " + touch) { finish(toggleDrag) }),
            pair(item(Icon.SLIDERS, liveTitle, more = true) { livePage(0) },
                item(Icon.DOWNLOAD, t("Lưu báo cáo tối ưu", "Save optimization report")) { finish(report) }),
            pair(item(Icon.USB, "$devicesTitle · Bluetooth / OTG", more = true) { hardware() },
                if (tray.isEmpty()) null else item(Icon.WINDOWS, "$trayTitle · ${tray.size}", more = true) {
                    trayPage(0)
                })
        )
    }

    private fun choices(name: String, names: List<String>, selected: Int, choose: (Int) -> Unit,
                        parent: () -> Unit = ::mainPage) = page(parent) {
        header(name, back)
        group(*names.mapIndexed { i, value ->
            item(Icon.SLIDERS, value, checked = selected == i) { finish { choose(i) } }
        }.toTypedArray())
    }

    private fun fluidPage(parent: () -> Unit = ::mainPage) {
        page(parent) {
            header("Vigil FluidMotion", back)
            val enabled = Store.fluid(host) == 2
            group(
                item(Icon.FRAMES, off, checked = !enabled) { finish { Store.setFluid(host, 0) } },
                item(Icon.FRAMES, "2×", checked = enabled) { finish { Store.setFluid(host, 2) } },
                item(Icon.GAUGE, flowTitle, if (Store.flow(host)) on else off, more = true) {
                    choices(flowTitle, listOf(off, on), if (Store.flow(host)) 1 else 0,
                        { Store.setFlow(host, it == 1) }, { fluidPage(parent) })
                }
            )
        }
    }

    private fun livePage(index: Int) {
        val options = Engine.optList().filter { it.live }
        val range = MenuPage(options.size, index, 3)
        page {
            header(liveTitle, back, range, ::livePage)
            val rows = mutableListOf(pair(
                item(Icon.FRAMES, "FluidMotion", more = true) { fluidPage { livePage(index) } },
                item(Icon.SPARKLE, "Vigil RCAS", more = true) {
                    choices("Vigil RCAS", listOf(off, t("Nhẹ", "Lite"), t("Vừa", "Medium"),
                        t("Mạnh", "Ultra")), Store.sharpness(host), { Store.setSharpness(host, it) },
                        { livePage(index) })
                }
            ))
            for (i in range.items) {
                val opt = options[i]
                rows.add(item(Icon.SLIDERS, opt.what, opt.name + " · " + if (opt.on) on else off,
                    checked = opt.on) {
                    Engine.optSet(opt.name, !opt.on)
                    livePage(index)
                })
            }
            group(*rows.toTypedArray())
        }
    }

    private fun trayPage(index: Int) {
        val range = MenuPage(tray.size, index, 4)
        page {
            header(trayTitle, back, range, ::trayPage)
            group(*range.items.map { i ->
                item(Icon.WINDOWS, tray[i].title) {
                    finish {
                        if (!Engine.traySelect(tray[i].id)) Toast.makeText(host,
                            t("Biểu tượng đã đóng", "Tray icon is no longer available"), Toast.LENGTH_SHORT).show()
                    }
                }
            }.toTypedArray())
        }
    }

    private fun hardware() = page {
        val devices = InputDevice.getDeviceIds().asSequence().mapNotNull { InputDevice.getDevice(it) }
            .filter { !it.isVirtual && it.isExternal }
        val keys = devices.any { it.supportsSource(InputDevice.SOURCE_KEYBOARD) &&
            it.keyboardType == InputDevice.KEYBOARD_TYPE_ALPHABETIC }
        val mouse = devices.any { it.supportsSource(InputDevice.SOURCE_MOUSE) ||
            it.supportsSource(InputDevice.SOURCE_MOUSE_RELATIVE) }
        fun status(found: Boolean) = if (found) t("Đã kết nối", "Connected") else t("Chưa thấy", "Not detected")
        header(devicesTitle, back)
        group(
            pair(item(Icon.KEYBOARD, t("Bàn phím", "Keyboard"), status(keys)),
                item(Icon.MOUSE, t("Chuột", "Mouse"), status(mouse))),
            item(Icon.USB, t("Cắm đầu thu USB qua OTG hoặc ghép đôi qua Bluetooth.",
                "Connect a USB receiver via OTG or pair via Bluetooth.")),
            item(Icon.LOCK, if (capture) t("Dùng con trỏ tự do", "Use free cursor")
                else t("Khóa chuột để xoay camera", "Capture mouse for camera control")) { finish(toggleCapture) },
            item(Icon.GEAR, t("Cài đặt Bluetooth", "Bluetooth settings"), more = true) {
                finish {
                    try { host.startActivity(Intent(Settings.ACTION_BLUETOOTH_SETTINGS)) }
                    catch (_: ActivityNotFoundException) {
                        Toast.makeText(host, t("Mở Bluetooth trong Cài đặt của máy",
                            "Open Bluetooth in device settings"), Toast.LENGTH_SHORT).show()
                    }
                }
            }
        )
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        when (event.keyCode) {
            KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BUTTON_B,
            KeyEvent.KEYCODE_MENU -> {
                if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) backKey.down(event.keyCode)
                if (event.action == KeyEvent.ACTION_UP && backKey.up(event.keyCode, event.isCanceled)) back()
                return true
            }
            KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER,
            KeyEvent.KEYCODE_NUMPAD_ENTER, KeyEvent.KEYCODE_SPACE -> {
                val view = currentFocus ?: return true
                if (event.action == KeyEvent.ACTION_DOWN) view.isPressed = true
                if (event.action == KeyEvent.ACTION_UP && view.isPressed) {
                    view.isPressed = false
                    if (!event.isCanceled) view.performClick()
                }
                return true
            }
        }
        return super.dispatchKeyEvent(event)
    }

    @Suppress("DEPRECATION")
    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        if (!event.isFromSource(InputDevice.SOURCE_JOYSTICK)) return super.dispatchGenericMotionEvent(event)
        val x = event.getAxisValue(MotionEvent.AXIS_X) + event.getAxisValue(MotionEvent.AXIS_HAT_X)
        val y = event.getAxisValue(MotionEvent.AXIS_Y) + event.getAxisValue(MotionEvent.AXIS_HAT_Y)
        val direction = when {
            x < -.55f -> View.FOCUS_LEFT
            x > .55f -> View.FOCUS_RIGHT
            y < -.55f -> View.FOCUS_UP
            y > .55f -> View.FOCUS_DOWN
            else -> 0
        }
        if (direction != 0 && stick != direction) {
            val focused = currentFocus
            if (focused == null) root.requestFocusFromTouch()
            else focused.focusSearch(direction)?.requestFocusFromTouch()
        }
        stick = direction
        return true
    }
}
