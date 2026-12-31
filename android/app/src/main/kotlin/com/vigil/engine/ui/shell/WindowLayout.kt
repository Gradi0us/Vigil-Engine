package com.vigil.engine.ui.shell

import kotlin.math.abs
import kotlin.math.ln
import kotlin.math.min

/** Tọa độ cục bộ. Chỉ đổi sang dp khi đọc và ghi. */
internal data class Box(var x: Float, var y: Float, var w: Float, var h: Float) {
    constructor() : this(0f, 0f, 0f, 0f)
    val right get() = x + w
    val bottom get() = y + h

    fun set(left: Float, top: Float, width: Float, height: Float): Box {
        x = left
        y = top
        w = width
        h = height
        return this
    }

    fun set(b: Box) = set(b.x, b.y, b.w, b.h)
    fun mix(a: Box, b: Box, t: Float) = set(
        a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
        a.w + (b.w - a.w) * t, a.h + (b.h - a.h) * t
    )

    fun scaled(f: Float) = Box(x * f, y * f, w * f, h * f)
}

internal enum class Snap { NONE, LEFT, RIGHT, FULL }

internal class WindowLayout(val area: Box, minimumWidth: Float, minimumHeight: Float, val initialArea: Box = area) {
    private val minW = min(minimumWidth, area.w / 2)
    private val minH = min(minimumHeight, initialArea.h)

    fun place(w: Float, h: Float, stored: Box?, previous: Box?, step: Float): Box {
        val available = WindowLayout(initialArea, minW, minH)
        return if (stored != null && previous == null) available.fit(stored.copy())
            else available.initial(stored?.w ?: w, stored?.h ?: h, previous, step)
    }

    fun fit(b: Box): Box {
        b.w = b.w.coerceIn(minW, area.w)
        b.h = b.h.coerceIn(minH, area.h)
        b.x = b.x.coerceIn(area.x, maxOf(area.x, area.right - b.w))
        b.y = b.y.coerceIn(area.y, maxOf(area.y, area.bottom - b.h))
        return b
    }

    fun initial(w: Float, h: Float, previous: Box?, step: Float): Box {
        val b = fit(Box(area.x, area.y, w, h))
        b.x = area.x + (area.w - b.w) / 2
        b.y = area.y + (area.h - b.h) / 2
        if (previous != null) {
            b.x = previous.x + step
            b.y = previous.y + step
            if (b.right > area.right && previous.x - step >= area.x) b.x = previous.x - step
            if (b.bottom > area.bottom && previous.y - step >= area.y) b.y = previous.y - step
        }
        return fit(b)
    }

    fun edge(x: Float, y: Float, reach: Float) = when {
        y <= area.y + reach -> Snap.FULL
        x <= area.x + reach -> Snap.LEFT
        x >= area.right - reach -> Snap.RIGHT
        else -> Snap.NONE
    }

    fun target(snap: Snap, out: Box): Box {
        val half = (area.w / 2).toInt().toFloat()
        return when (snap) {
            Snap.LEFT -> out.set(area.x, area.y, half, area.h)
            Snap.RIGHT -> out.set(area.x + half, area.y, area.w - half, area.h)
            Snap.FULL -> out.set(area)
            Snap.NONE -> out
        }
    }

    /** Giữ mép đối diện đứng yên, kể cả khi trỏ vượt khỏi màn hình. */
    fun resize(start: Box, horizontal: Int, vertical: Int, dx: Float, dy: Float, out: Box) {
        val left = if (horizontal < 0) (start.x + dx).coerceIn(area.x, maxOf(area.x, start.right - minW)) else start.x
        val top = if (vertical < 0) (start.y + dy).coerceIn(area.y, maxOf(area.y, start.bottom - minH)) else start.y
        val right = if (horizontal > 0) (start.right + dx).coerceIn(min(area.right, left + minW), area.right) else start.right
        val bottom = if (vertical > 0) (start.bottom + dy).coerceIn(min(area.bottom, top + minH), area.bottom) else start.bottom
        out.set(left, top, right - left, bottom - top)
    }
}

/** Luôn tính lại từ cỡ mong muốn. Lề và Dock chỉ giới hạn bản hiển thị. */
internal class WindowPlacement(
    private val width: Float, private val height: Float, private val previous: Box?,
    private val step: Float, stored: Box?, private val fillHeight: Boolean
) {
    private var preferred = stored?.copy()
    private var moved = false
    private var tall = false

    fun normal(layout: WindowLayout): Box {
        val saved = preferred
        if (moved && saved != null) return layout.fit(saved.copy().apply {
            // Chỉ che Dock khi người dùng tự kéo cao cửa sổ.
            if (!tall) h = min(h, layout.initialArea.h)
        })
        return layout.place(width, if (fillHeight) layout.initialArea.h else height, saved, previous, step)
    }

    fun change(box: Box, resizeX: Boolean, resizeY: Boolean,
               move: Boolean = !resizeX && !resizeY): Box {
        val result = box.copy()
        // Lần kéo đầu tiên cũng có thể xảy ra khi chiều cao đang bị giới hạn.
        val old = preferred
        if (!resizeX) {
            result.w = old?.w ?: width
            if (!move && old != null) result.x = old.x
        }
        if (!resizeY) {
            result.h = old?.h ?: if (fillHeight) box.h else height
            if (!move && old != null) result.y = old.y
        }
        // Phóng to hay ghép nửa không phải là tự đặt lại khung.
        if (!move && !resizeX && !resizeY && !moved) return result
        moved = true
        tall = tall || resizeY
        preferred = result
        return result.copy()
    }
}

internal enum class State { VISIBLE, MINIMIZED, BEHIND, CLOSING }

/** Thứ tự từ sau ra trước. Cửa sổ ẩn vẫn chọn được từ Dock và lưới. */
internal class WindowOrder {
    private val states = linkedMapOf<String, State>()
    var guest = false
    val front get() = if (guest) null else states.keys.lastOrNull { states[it] == State.VISIBLE }
    val ids get() = states.keys.filter { states[it] != State.CLOSING }

    fun show(id: String) {
        guest = false
        states.remove(id)
        states[id] = State.VISIBLE
    }

    fun hide(id: String, state: State) {
        if (id in states) states[id] = state
    }

    fun remove(id: String) { states.remove(id) }
    operator fun get(id: String) = states[id]

    fun cycle(): String? {
        val current = front ?: return null
        return ids.firstOrNull { it != current && states[it] == State.VISIBLE }
            ?: ids.firstOrNull { it != current }
    }
}

internal object Placements {
    // Mã độ dài cho phép id có cả dấu phân cách.
    fun encode(items: Map<String, Box>) = buildString {
        for ((id, b) in items) {
            append(id.length).append(':').append(id)
            append(b.x).append(',').append(b.y).append(',').append(b.w).append(',').append(b.h).append('|')
        }
    }

    fun decode(raw: String): MutableMap<String, Box> {
        val items = mutableMapOf<String, Box>()
        var index = 0
        while (index < raw.length) {
            val colon = raw.indexOf(':', index)
            if (colon < 0) return mutableMapOf()
            val size = raw.substring(index, colon).toIntOrNull() ?: return mutableMapOf()
            if (size <= 0 || size >= raw.length - colon) return mutableMapOf()
            val start = colon + 1 + size
            val end = raw.indexOf('|', start)
            if (end < 0) return mutableMapOf()
            val values = raw.substring(start, end).split(',').map {
                it.toFloatOrNull()?.takeIf { v -> v.isFinite() && abs(v) <= 100000 } ?: return mutableMapOf()
            }
            if (values.size != 4 || values[2] <= 0 || values[3] <= 0) return mutableMapOf()
            items[raw.substring(colon + 1, start)] = Box(values[0], values[1], values[2], values[3])
            index = end + 1
        }
        return items
    }
}

internal class WindowGrid(val count: Int, area: Box, gap: Float, caption: Float) {
    val columns: Int
    val cells: List<Box>
    init {
        // Chọn ô gần tỉ lệ cửa sổ ngang. Hàng cuối căn giữa.
        fun rows(n: Int) = (count + n - 1) / n
        columns = (1..count).minByOrNull {
            val w = (area.w / it - gap).coerceAtLeast(1f)
            val h = (area.h / rows(it) - gap - caption).coerceAtLeast(1f)
            abs(ln(w / h / 2.25f)) + .15f * (rows(it) * it - count) / count
        } ?: 1
        val cw = area.w / columns
        val ch = area.h / maxOf(rows(columns), 1)
        val pad = minOf(gap, cw / 4, ch / 4)
        cells = List(count) {
            val row = it / columns
            val n = min(columns, count - row * columns)
            Box(area.x + (columns - n) * cw / 2 + it % columns * cw + pad / 2,
                area.y + row * ch + pad / 2, cw - pad, ch - pad)
        }
    }

    fun move(index: Int, dx: Int, dy: Int): Int {
        val row = index / columns
        val dest = row + dy
        if (dest < 0 || dest * columns >= count) return index
        val n = min(columns, count - row * columns)
        val m = min(columns, count - dest * columns)
        return dest * columns + (index % columns + dx + (m - n) / 2).coerceIn(0, m - 1)
    }
}
