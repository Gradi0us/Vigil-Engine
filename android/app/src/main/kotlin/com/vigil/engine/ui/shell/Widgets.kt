package com.vigil.engine.ui.shell

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.SharedPreferences
import android.content.res.Configuration
import android.os.Build
import android.view.View
import android.view.ViewGroup
import com.vigil.engine.Look.t
import com.vigil.engine.Store
import com.vigil.engine.ui.glass.Backdrop
import com.vigil.engine.ui.kit.MenuPopup
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui

/** Khai báo mở rộng cho đến khi khóa được đưa vào Theme. */
internal val Ui.WIDGETS: String get() = "ui.widgets"

/** Cùng gốc tọa độ với lưới biểu tượng. Chỉ ba ô nhận chạm. */
internal class Widgets(
    c: Context,
    private val behind: Backdrop,
    private val onAdd: () -> Unit,
    private val onClock: (() -> Unit)? = null,
    private val onMachine: (() -> Unit)? = null,
    private val popup: ((View, List<MenuPopup.Item>) -> Unit)? = null,
    private val read: () -> WidgetData = { WidgetData.read(c) }
) : ViewGroup(c), SharedPreferences.OnSharedPreferenceChangeListener {
    private val prefs = Store.prefs(c)
    private var mask = prefs.getInt(Ui.WIDGETS, WidgetLayout.ALL)
    private val clock = ClockTile(c, behind)
    private val machine = MachineTile(c, behind)
    private val game = GameTile(c, behind)
    private val tiles = arrayOf(clock, machine, game)
    private var current: WidgetGame? = null
    private var grid: WidgetLayout? = null
    private var safe = SafeArea.calculate(resources.displayMetrics.density)
    private var limit = Int.MAX_VALUE
    private var dock = defaultDock()
    private var measuredDock: Int? = null
    var onSafeArea: ((SafeArea) -> Unit)? = null
    private val listener = SafeAreaListener {
        safe = it
        requestLayout()
        onSafeArea?.invoke(it)
    }
    private val events = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) = refresh()
    }
    private val filter = IntentFilter().apply {
        addAction(Intent.ACTION_TIME_TICK)
        addAction(Intent.ACTION_TIME_CHANGED)
        addAction(Intent.ACTION_TIMEZONE_CHANGED)
        addAction(Intent.ACTION_DATE_CHANGED)
        addAction(Intent.ACTION_BATTERY_CHANGED)
        addAction(Intent.ACTION_LOCALE_CHANGED)
    }

    init {
        clipChildren = false
        setOnApplyWindowInsetsListener(listener)
        for (tile in tiles) {
            addView(tile)
            tile.setOnLongClickListener { showMenu(it); true }
        }
        clock.setOnClickListener { if (onClock == null) showMenu(it) else onClock.invoke() }
        machine.setOnClickListener { if (onMachine == null) showMenu(it) else onMachine.invoke() }
        game.setOnClickListener { (current?.play ?: onAdd).invoke() }
    }

    private fun defaultDock() = Ui.px(context, maxOf(Dim.HIT, Dim.DOCK_CELL * Ui.dockSize(context)) + Dim.ROW_PAD / 2)

    /** Mép trái lưới và chiều cao phần Dock nhìn thấy, không gồm lề dưới. */
    fun setLimits(iconsLeft: Int = Int.MAX_VALUE, dockHeight: Int? = null) {
        val next = dockHeight?.coerceAtLeast(0)
        if (limit == iconsLeft && measuredDock == next) return
        limit = iconsLeft
        measuredDock = next
        dock = next ?: defaultDock()
        requestLayout()
    }

    fun items(): List<MenuPopup.Item> = WidgetKind.entries.map { kind ->
        val name = when (kind) {
            WidgetKind.CLOCK -> t("Lịch và giờ", "Calendar and time")
            WidgetKind.MACHINE -> t("Máy", "Computer")
            WidgetKind.GAME -> t("Chơi tiếp", "Continue playing")
        }
        MenuPopup.Item(name, checked = mask and kind.bit != 0) {
            prefs.edit().putInt(Ui.WIDGETS, mask xor kind.bit).apply()
        }
    }

    fun showMenu(anchor: View) {
        if (popup != null) popup.invoke(anchor, items()) else MenuPopup(context, items(), behind).show(anchor)
    }

    fun refresh() {
        if (mask and WidgetKind.GAME.bit == 0) {
            current = null
            game.clearCover()
        }
        if (mask and WidgetLayout.ALL == 0) return
        val data = read()
        if (mask and WidgetKind.GAME.bit != 0) current = data.game
        for (tile in tiles) if (mask and tile.kind.bit != 0) tile.bind(data)
    }

    private fun restyle() {
        dock = measuredDock ?: defaultDock()
        for (tile in tiles) tile.restyle()
        requestApplyInsets()
        requestLayout()
        refresh()
    }

    override fun onSharedPreferenceChanged(sharedPreferences: SharedPreferences, key: String?) {
        when (key) {
            Ui.WIDGETS, null -> {
                mask = prefs.getInt(Ui.WIDGETS, WidgetLayout.ALL)
                restyle()
            }
            Ui.ACCENT, Ui.MODE, Ui.DOCK_SIZE -> restyle()
        }
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        restyle()
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        mask = prefs.getInt(Ui.WIDGETS, WidgetLayout.ALL)
        prefs.registerOnSharedPreferenceChangeListener(this)
        if (Build.VERSION.SDK_INT >= 33) context.registerReceiver(events, filter, Context.RECEIVER_NOT_EXPORTED)
        else context.registerReceiver(events, filter)
        restyle()
    }

    override fun onVisibilityAggregated(isVisible: Boolean) {
        super.onVisibilityAggregated(isVisible)
        if (isVisible && isAttachedToWindow) refresh()
    }

    override fun onDetachedFromWindow() {
        context.unregisterReceiver(events)
        prefs.unregisterOnSharedPreferenceChangeListener(this)
        current = null
        game.clearCover()
        super.onDetachedFromWindow()
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val w = MeasureSpec.getSize(widthMeasureSpec)
        val h = MeasureSpec.getSize(heightMeasureSpec)
        val layout = WidgetLayout.fit(safe, resources.displayMetrics.density, w, h, limit, dock, mask)
        grid = layout
        for (tile in tiles) {
            tile.visibility = if (layout.shows(tile.kind)) VISIBLE else GONE
            if (tile.visibility == VISIBLE) tile.measure(
                MeasureSpec.makeMeasureSpec(layout.width(tile.kind), MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(layout.side, MeasureSpec.EXACTLY)
            )
        }
        setMeasuredDimension(w, h)
    }

    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        val layout = grid ?: return
        for (tile in tiles) if (tile.visibility == VISIBLE) {
            val x = layout.x(tile.kind)
            val y = layout.y(tile.kind)
            tile.layout(x, y, x + tile.measuredWidth, y + tile.measuredHeight)
        }
    }
}
