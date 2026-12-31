package com.vigil.engine.ui.shell

import kotlin.math.abs

/** Ảnh nằm giữa ô. Huy hiệu đi theo góc ảnh, cả khi cửa sổ đứng. */
internal class DockPreview(width: Int, height: Int, size: Int) {
    private val scale = minOf(size * 1.45f / width, size.toFloat() / height)
    val image = Box(0f, 0f, width * scale, minOf(size.toFloat(), height * scale))
    val badge = size * .4f
    val slot = maxOf(size.toFloat(), image.w)
    init {
        image.x = (slot - image.w) / 2
        image.y = (size - image.h) / 2
    }
    val badgeX = (image.right - badge * .85f).coerceIn(0f, slot - badge)
    val badgeY = (image.bottom - badge * .7f).coerceIn(0f, size - badge)
}

internal fun dockScale(distance: Float, zoom: Float): Float {
    val k = (1f - abs(distance) / 2.5f).coerceIn(0f, 1f)
    return 1f + zoom * k * k * (3f - 2f*k)
}

internal fun hideDock(revealed: Boolean, maximized: Boolean, overlap: Boolean, autoHide: Boolean) =
    !revealed && (maximized || overlap || autoHide)

internal fun Box.touches(left: Float, top: Float, right: Float, bottom: Float) =
    w > 0 && h > 0 && left < right && top < bottom &&
        left < this.right && right > x && top < this.bottom && bottom > y

internal data class DesktopWindow(val bounds: Box, val maximized: Boolean)

internal fun hideDock(revealed: Boolean, dock: Box, windows: List<DesktopWindow>, autoHide: Boolean) =
    hideDock(revealed, windows.any { it.maximized }, windows.any {
        val b = it.bounds
        dock.touches(b.x, b.y, b.right, b.bottom)
    }, autoHide)

/** Diện tích hợp các phần giao, không đếm hai lần nơi các cửa sổ chồng nhau. */
internal fun Box.coveredBy(windows: List<DesktopWindow>): Boolean {
    if (w <= 0 || h <= 0 || windows.isEmpty()) return false
    val threshold = w * h / 4
    val cuts = mutableListOf<Box>()
    for (window in windows) {
        val b = window.bounds
        val l = maxOf(x, b.x)
        val t = maxOf(y, b.y)
        val width = minOf(right, b.right) - l
        val height = minOf(bottom, b.bottom) - t
        if (width <= 0 || height <= 0) continue
        if (width * height >= threshold) return true
        cuts.add(Box(l, t, width, height))
    }
    if (cuts.size < 2) return false
    cuts.sortBy { it.y }
    val edges = cuts.flatMap { listOf(it.x, it.right) }.distinct().sorted()
    var area = 0f
    for (i in 1 until edges.size) {
        val start = edges[i - 1]
        var end = y
        for (cut in cuts) {
            if (cut.x > start || cut.right <= start || cut.bottom <= end) continue
            area += (edges[i] - start) * (cut.bottom - maxOf(end, cut.y))
            if (area >= threshold) return true
            end = cut.bottom
        }
    }
    return false
}

/** Trượt qua rồi quay lại cũng không còn là một lần chạm. */
internal class DockTap(private val slop: Int) {
    private var x = 0f
    private var y = 0f
    private var valid = false
    fun down(x: Float, y: Float) {
        this.x = x
        this.y = y
        valid = true
    }
    fun cancel() { valid = false }
    fun track(x: Float, y: Float): Boolean {
        val dx = x - this.x
        val dy = y - this.y
        if (dx * dx + dy * dy > slop * slop) cancel()
        return valid
    }
}
