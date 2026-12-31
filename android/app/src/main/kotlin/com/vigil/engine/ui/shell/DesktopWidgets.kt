package com.vigil.engine.ui.shell

import android.view.ViewGroup
import com.vigil.engine.DesktopActivity
import com.vigil.engine.ui.apps.ProgramTiles
import kotlin.math.roundToInt

/** Mỗi trang đi hết một cột trước khi sang cột tiếp theo bên trái. */
internal fun desktopOrder(count: Int, columns: Int, rows: Int): List<Int> {
    val page = rows * columns
    val size = count / page * page + minOf(count % page, rows) * columns
    return List(size) { it / page * page + (columns - 1 - it % columns) * rows + it % page / columns }
}

/** Tọa độ cục bộ trong khung đã trừ lề. Ô 0 nằm trên cùng bên phải. */
internal class DesktopGrid(count: Int, availableWidth: Int, availableHeight: Int, density: Float) {
    val cellWidth = (88 * density).roundToInt().coerceAtLeast(1)
    val cellHeight = (86 * density).roundToInt().coerceAtLeast(1)
    val rows = (availableHeight / cellHeight).coerceAtMost(15)
    val size = minOf(count, 15, rows * (availableWidth / cellWidth))
    val columns = if (size == 0) 0 else (size + rows - 1) / rows
    val width = columns * cellWidth
    fun x(i: Int) = width - (i / rows + 1) * cellWidth
    fun y(i: Int) = (i % rows) * cellHeight
}

internal class DesktopIcons(private val a: DesktopActivity) : ViewGroup(a) {
    private lateinit var grid: DesktopGrid

    init {
        clipChildren = false
        clipToPadding = false
        layoutDirection = LAYOUT_DIRECTION_LTR
    }

    fun refresh() {
        val games = a.shelf.programs.take(15)
        val tiles = ProgramTiles(a, games, false, true)
        if (childCount > games.size) removeViews(games.size, childCount - games.size)
        for (i in games.indices) {
            val old = getChildAt(i)
            val tile = tiles.getView(i, old, this)
            if (old == null) addView(tile)
        }
        visibility = if (games.isEmpty()) GONE else VISIBLE
        requestLayout()
    }

    override fun onMeasure(w: Int, h: Int) {
        val height = MeasureSpec.getSize(h)
        grid = DesktopGrid(childCount, MeasureSpec.getSize(w), height, resources.displayMetrics.density)
        for (i in 0 until childCount) {
            val tile = getChildAt(i)
            tile.visibility = if (i < grid.size) VISIBLE else GONE
            if (i < grid.size) tile.measure(
                MeasureSpec.makeMeasureSpec(grid.cellWidth, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(grid.cellHeight, MeasureSpec.EXACTLY)
            )
        }
        setMeasuredDimension(grid.width, height)
    }

    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        if (grid.size == 0) return
        for (i in 0 until grid.size) {
            val x = grid.x(i)
            val y = grid.y(i)
            getChildAt(i).layout(x, y, x + grid.cellWidth, y + grid.cellHeight)
        }
    }
}
