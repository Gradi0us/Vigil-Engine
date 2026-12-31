package com.vigil.engine.ui.shell

import android.os.Build
import android.view.RoundedCorner
import android.view.View
import android.view.WindowInsets
import com.vigil.engine.ui.theme.Dim
import kotlin.math.ceil
import kotlin.math.roundToInt
import kotlin.math.sqrt

/** Mọi khoảng lùi đều tính bằng px, từ mép tương ứng của màn hình. */
internal data class SafeArea(
    val left: Int, val top: Int, val right: Int, val bottom: Int,
    val barLeft: Int, val barRight: Int, val barTop: Int, val dockBottom: Int,
    val windowLeft: Int, val windowTop: Int, val windowRight: Int, val windowBottom: Int
) {
    data class Edges(val left: Int = 0, val top: Int = 0, val right: Int = 0, val bottom: Int = 0)
    data class Corners(val topLeft: Int, val topRight: Int, val bottomRight: Int, val bottomLeft: Int) {
        constructor(radius: Int) : this(radius, radius, radius, radius)
    }

    // Căn mép ô ngoài cùng theo phần chữ của đồng hồ.
    fun iconRight(clockPadding: Int) = maxOf(right, barRight + clockPadding)

    fun windowBounds(width: Int, height: Int) = Box(
        windowLeft.toFloat(), windowTop.toFloat(),
        (width - windowLeft - windowRight).coerceAtLeast(0).toFloat(),
        (height - windowTop - windowBottom).coerceAtLeast(0).toFloat()
    )

    /** Chừa chỗ kể cả khi Dock đang trượt hoặc bị một cửa sổ khác che. */
    fun initialBounds(width: Int, height: Int, dockHeight: Int, gap: Int) =
        windowBounds(width, height).apply {
            h = minOf(h, height - dockBottom - dockHeight - gap - y).coerceAtLeast(0f)
        }

    companion object {
        // Góc trái trên có tâm (r, r). Làm tròn ra ngoài để chữ không chạm cung.
        private fun arc(radius: Int, y: Int): Int {
            val r = radius.coerceAtLeast(0).toDouble()
            val dy = r - y.toDouble().coerceIn(0.0, r)
            return ceil(r - sqrt(r * r - dy * dy)).toInt()
        }

        fun calculate(
            density: Float,
            corners: Corners = Corners((Dim.ROW_PAD * 2 * density).roundToInt()),
            cutout: Edges = Edges(),
            gestures: Edges = Edges(),
            rowY: Int = (Dim.MENU_BAR * density / 2).roundToInt()
        ): SafeArea {
            fun px(dp: Float) = (dp * density).roundToInt()
            val upper = maxOf(corners.topLeft, corners.topRight)
            val lower = maxOf(corners.bottomLeft, corners.bottomRight)
            // Giao với đường chéo cho hình chữ nhật lọt cả bốn góc.
            fun diagonal(r: Int) = ceil(r * (1 - sqrt(.5))).toInt()
            val edge = maxOf(cutout.left, cutout.right, gestures.left, gestures.right, 0)
            val side = maxOf(edge, diagonal(maxOf(upper, lower)))
            val barTop = maxOf(cutout.top, gestures.top, 0)
            val top = maxOf(barTop, diagonal(upper))
            val bottom = maxOf(cutout.bottom, gestures.bottom, diagonal(lower), 0)
            val gap = px(Dim.HIT / 4)
            val bar = maxOf(edge, arc(upper, barTop + rowY)) + gap
            val margin = px(Dim.MENU_BAR / 2)
            val horizontal = maxOf(side, edge + margin)
            return SafeArea(
                side, top, side, bottom, bar, bar, barTop, maxOf(bottom, gap),
                horizontal, maxOf(top, barTop + px(Dim.MENU_BAR) + px(Dim.LIGHT_GAP)),
                horizontal, maxOf(bottom, maxOf(gestures.bottom, cutout.bottom) + margin)
            )
        }
    }
}

/** Gắn vào một View toàn màn hình riêng để không thay bộ nghe của cửa sổ. */
internal class SafeAreaListener(private val update: (SafeArea) -> Unit) : View.OnApplyWindowInsetsListener {
    private var last: SafeArea? = null

    @Suppress("DEPRECATION")
    override fun onApplyWindowInsets(view: View, insets: WindowInsets): WindowInsets {
        val density = view.resources.displayMetrics.density
        val cut = insets.displayCutout
        val cutout = if (cut == null) SafeArea.Edges() else
            SafeArea.Edges(cut.safeInsetLeft, cut.safeInsetTop, cut.safeInsetRight, cut.safeInsetBottom)
        val g = if (Build.VERSION.SDK_INT >= 30) insets.getInsets(WindowInsets.Type.systemGestures())
            else insets.systemGestureInsets
        val mandatory = if (Build.VERSION.SDK_INT >= 30)
            insets.getInsetsIgnoringVisibility(WindowInsets.Type.mandatorySystemGestures())
        else insets.mandatorySystemGestureInsets
        val gestures = SafeArea.Edges(g.left, g.top, g.right, maxOf(g.bottom, mandatory.bottom))
        val area = if (Build.VERSION.SDK_INT >= 31) {
            // Android trả góc theo hướng hiển thị hiện tại, kể cả khi xoay 180 độ.
            fun radius(position: Int) = insets.getRoundedCorner(position)?.radius ?: 0
            val corners = SafeArea.Corners(
                radius(RoundedCorner.POSITION_TOP_LEFT), radius(RoundedCorner.POSITION_TOP_RIGHT),
                radius(RoundedCorner.POSITION_BOTTOM_RIGHT), radius(RoundedCorner.POSITION_BOTTOM_LEFT)
            )
            SafeArea.calculate(density, corners, cutout, gestures)
        } else SafeArea.calculate(density, cutout = cutout, gestures = gestures)
        if (last != area) {
            last = area
            update(area)
        }
        return insets
    }
}
