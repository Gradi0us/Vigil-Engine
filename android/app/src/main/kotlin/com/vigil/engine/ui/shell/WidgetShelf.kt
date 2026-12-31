package com.vigil.engine.ui.shell

import android.view.View
import com.vigil.engine.Core
import com.vigil.engine.Covers
import com.vigil.engine.DesktopActivity
import com.vigil.engine.Program
import com.vigil.engine.ui.glass.Backdrop
import com.vigil.engine.ui.kit.GameArt
import com.vigil.engine.ui.theme.Ui

/** Nối dữ liệu Desktop với các ô, giữ tối đa một bìa và không đọc ảnh theo nhịp đồng hồ. */
internal class WidgetShelf(
    private val a: DesktopActivity, behind: Backdrop, private val icons: View
) : View.OnAttachStateChangeListener {
    private var dark = false
    private var selected: Program? = null
    private var job: Core.Job? = null
    private var game: WidgetGame? = null
    var dockHeight: Int? = null
        set(value) {
            field = value
            align()
        }
    val view = Widgets(a, behind,
        onAdd = { a.shelf.library.add() },
        onMachine = { a.apps.open("settings") },
        popup = { anchor, items -> a.apps.popup(anchor, items) }
    ) { WidgetData.read(a, game) }

    private val bounds = View.OnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> align() }

    init {
        view.setLimits(iconsLeft = 0)
        view.addOnAttachStateChangeListener(this)
    }

    private fun align() {
        val edge = if (icons.visibility != View.VISIBLE) Int.MAX_VALUE else icons.left
        view.setLimits(edge, dockHeight)
    }

    fun refresh() {
        align()
        val shelf = a.shelf
        val recent = recentProgram(shelf.order.recent, shelf.programs)
        val worker = shelf.worker
        val request = worker.job
        val night = Ui.dark(a)
        if (recent !== selected || request !== job || night != dark) {
            dark = night
            selected = recent
            job = request
            game = recent?.let { p -> WidgetGame(p.name) { a.run(p) } }
            val entry = game
            if (recent != null && entry != null && worker.active && view.isAttachedToWindow) {
                val size = Ui.px(a, WidgetLayout.SIDE)
                worker.execute {
                    val image = Covers.picture(a, recent, size)
                    // Covers cũng trả về biểu tượng EXE, kể cả ảnh vuông kín bốn góc.
                    val cover = image?.takeIf {
                        recent.library && (!GameArt.isBadge(it.width, it.height) ||
                            GameArt.isPicture(it) && !it.sameAs(Covers.picture(a, Program(recent.name, recent.exe), size)))
                    }
                    val icon = if (cover == null) shelf.dockIcon(recent, image, night) else null
                    a.runOnUiThread {
                        if (game === entry && view.isAttachedToWindow && worker.active && worker.job === request) {
                            game = entry.copy(cover = cover, icon = icon)
                            view.refresh()
                        }
                    }
                }
            } else job = null
        }
        view.refresh()
    }

    override fun onViewAttachedToWindow(v: View) {
        icons.addOnLayoutChangeListener(bounds)
        refresh()
    }

    override fun onViewDetachedFromWindow(v: View) {
        icons.removeOnLayoutChangeListener(bounds)
        selected = null
        game = null
        job = null
    }
}

internal fun recentProgram(history: List<String>, programs: List<Program>): Program? =
    history.firstNotNullOfOrNull { path -> programs.firstOrNull { it.exe.path == path } }
