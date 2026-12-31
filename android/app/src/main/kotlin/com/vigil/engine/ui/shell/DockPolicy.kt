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

/** Đổi vị trí chấm về tọa độ mẫu trước khi kính phóng quanh tâm. */
internal fun dockSample(x: Float, width: Int, scale: Float, columns: Int): Int {
    val local = (x - width * .5f) / scale + width * .5f
    return (local * columns / width).toInt().coerceIn(0, columns - 1)
}

internal fun dockScale(distance: Float, zoom: Float): Float {
    if (abs(distance) >= 2.5f) return 1f
    return 1f + zoom * .5f * (1f + kotlin.math.cos(distance * (Math.PI / 2.5)).toFloat())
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


/** Mẫu thời gian cùng đồng hồ uptime với Choreographer. Giữ cả các mẫu gộp trong MOVE. */
internal class DockTrack {
    private val times = LongArray(16)
    private val points = FloatArray(16)
    private var head = 0
    private var count = 0
    fun reset() { count = 0 }
    fun add(t: Long, x: Float) {
        if (count > 0 && t < times[head]) return
        if (count == 0 || t > times[head]) {
            head = (head + 1) and 15
            count = minOf(16, count + 1)
        }
        times[head] = t
        points[head] = x
    }
    fun at(t: Long): Float {
        var i = head
        if (t >= times[i]) return points[i]
        for (j in 1 until count) {
            val prev = (i - 1) and 15
            if (times[prev] <= t) {
                val f = (t - times[prev]).toFloat() / (times[i] - times[prev])
                return points[prev] + (points[i] - points[prev]) * f
            }
            i = prev
        }
        return points[i]
    }
}

/** Cộng đúng phần nở của mỗi ảnh, kể cả hai nửa ô ngoài cùng. */
internal class DockLens(n: Int) {
    val slots = IntArray(n)
    val scale = FloatArray(n)
    val shift = FloatArray(n)
    var extra = 0f
        private set
    fun solve(centers: FloatArray, finger: Float, pitch: Int, zoom: Float,
              room: Float, left: Float, width: Float) {
        var total = 0f
        for (i in centers.indices) {
            val k = dockScale((finger - centers[i]) / pitch, zoom)
            val grow = slots[i] * (k - 1f)
            shift[i] = total + grow / 2f
            scale[i] = k
            total += grow
        }
        extra = minOf(total, room)
        // Dải đầy màn hình: để phía xa ngón tay trượt ra ngoài vùng cắt.
        val pivot = ((finger - left) / width.coerceAtLeast(1f)).coerceIn(0f, 1f)
        val offset = extra / 2f + (total - extra) * pivot
        for (i in centers.indices) shift[i] -= offset
    }
}

internal class IconPress(private val slop: Int) {
    private val tap = DockTap(slop)
    private var since = 0L
    private var mouse = false
    var moved = false
        private set
    var dragging = false
        private set
    fun down(x: Float, y: Float, time: Long, pointer: Boolean) {
        since = time
        mouse = pointer
        moved = false
        dragging = false
        tap.down(x, y)
    }
    fun track(x: Float, y: Float, time: Long) {
        if (!moved && !tap.track(x, y)) {
            moved = true
            dragging = mouse || time - since >= 300L
        }
    }
    fun menu(time: Long) = !moved && time - since >= 300L
}

/** Chỉ game ghim mới có thể được bỏ ghim. Thùng rác luôn đi qua hộp hỏi. */
internal enum class IconAction { RETURN, INSERT, UNPIN, CONFIRM }

internal fun iconAction(accept: Boolean, inside: Boolean, trash: Boolean, pinnedSource: Boolean) = when {
    !accept -> IconAction.RETURN
    inside && trash -> IconAction.CONFIRM
    inside -> IconAction.INSERT
    pinnedSource -> IconAction.UNPIN
    else -> IconAction.RETURN
}

internal fun insertBefore(row: MutableList<String>, key: String, before: String?) {
    if (key == before) return
    row.remove(key)
    val index = row.indexOf(before)
    row.add(if (index < 0) row.size else index, key)
}

internal fun overTrash(x: Float, center: Float, translation: Float, width: Int, wasOver: Boolean): Boolean {
    val half = width * .5f
    val delta = x - center
    return if (wasOver) delta >= -half && delta <= width else abs(delta - translation) <= half
}
