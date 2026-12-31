package com.vigil.engine.ui.shell

import kotlin.math.roundToInt

/** Mỗi trang đi hết một cột trước khi sang cột tiếp theo bên trái. */
internal fun desktopOrder(count: Int, columns: Int, rows: Int): List<Int> {
    val page = rows * columns
    val size = count / page * page + minOf(count % page, rows) * columns
    return List(size) { it / page * page + (columns - 1 - it % columns) * rows + it % page / columns }
}

/** Tọa độ cục bộ trong khung đã trừ lề. Ô 0 nằm trên cùng bên phải. */
internal class DesktopGrid(count: Int, availableWidth: Int, availableHeight: Int, density: Float, scale: Float = 1f) {
    private val factor = scale.coerceIn(.75f, 1.5f)
    // Chỉ hình đổi cỡ, chữ giữ nguyên như macOS.
    val cellWidth = ((88 + 53 * (factor - 1)) * density).roundToInt().coerceAtLeast(1)
    val cellHeight = ((33 + 53 * factor) * density).roundToInt().coerceAtLeast(1)
    val rows = (availableHeight / cellHeight).coerceAtMost(15)
    val capacity = rows * (availableWidth / cellWidth)
    val size = minOf(count, 15, capacity)
    val columns = if (size == 0) 0 else (size + rows - 1) / rows
    var width = columns * cellWidth
        private set
    fun span(last: Int) {
        if (rows > 0) width = (last / rows + 1) * cellWidth
    }
    fun hit(rightDistance: Float, y: Float): Int {
        if (capacity == 0 || rightDistance < 0f || y < 0f || y >= rows * cellHeight) return -1
        val slot = (rightDistance / cellWidth).toInt() * rows + (y / cellHeight).toInt()
        return if (slot < capacity) slot else -1
    }
    fun x(i: Int) = width - (i / rows + 1) * cellWidth
    fun y(i: Int) = (i % rows) * cellHeight
}


/** Lưu cột từ phải và hàng từ trên. Không ghi đè vị trí khi tạm thiếu chỗ. */
internal class IconSlots(val grid: DesktopGrid, keys: List<String>, saved: Set<String>) {
    val home = IntArray(grid.size) { -1 }
    val preview = IntArray(grid.size)
    init {
        for (entry in saved) {
            val col = entry.substringBefore(',').toIntOrNull() ?: continue
            val row = entry.substringAfter(',').substringBefore(':').toIntOrNull() ?: continue
            val i = keys.indexOf(entry.substringAfter(':'))
            if (i !in home.indices || row !in 0 until grid.rows || col !in 0 until grid.capacity / grid.rows) continue
            val slot = col * grid.rows + row
            if (slot !in home) home[i] = slot
        }
        var free = 0
        for (i in home.indices) if (home[i] < 0) {
            while (free in home) free++
            home[i] = free++
        }
        home.copyInto(preview)
        if (home.isNotEmpty()) grid.span(home.maxOrNull()!!)
    }

    fun move(from: Int, to: Int) {
        home.copyInto(preview)
        if (from !in home.indices || to !in 0 until grid.capacity) return
        val step = if (to > home[from]) -1 else 1
        preview[from] = to
        var slot = to
        while (slot != home[from]) {
            val displaced = home.indexOf(slot)
            if (displaced == -1) break
            slot += step
            preview[displaced] = slot
        }
    }

    fun save(keys: List<String>, old: Set<String>): Set<String> {
        val entries = old.filterTo(mutableSetOf()) { keys.indexOf(it.substringAfter(':')) in home.size until keys.size }
        for (i in preview.indices) entries.add("${preview[i] / grid.rows},${preview[i] % grid.rows}:${keys[i]}")
        return entries
    }
}
