package com.vigil.engine.ui.glass

import android.graphics.Bitmap
import android.graphics.Canvas
import android.view.View
import com.vigil.engine.ui.theme.Palette

/** Chỉ đọc lại nền khi ảnh, khung bố trí hoặc sắc kính đổi. Bỏ qua hiệu ứng nhấn, trượt. */
internal class GlassSamples(
    private val background: Backdrop, val columns: Int, val rows: Int,
    private val changed: (GlassSamples) -> Unit
) {
    private val image = Bitmap.createBitmap(columns, rows, Bitmap.Config.ARGB_8888)
    private val canvas = Canvas(image)
    val pixels = IntArray(columns * rows)
    private var version = -1
    private var x = 0
    private var y = 0
    private var w = 0
    private var h = 0
    private var tint = 0
    private var opacity = -1

    fun update(pane: GlassPane, palette: Palette, alpha: Int) {
        val parent = pane.parent as? View ?: return
        val left = pane.left + parent.left
        val top = pane.top + parent.top
        val revision = background.version
        if (pane.width <= 0 || pane.height <= 0 || !pane.isShown) return
        if (version == revision && x == left && y == top && w == pane.width && h == pane.height &&
            tint == palette.glass && opacity == alpha) return
        version = revision
        x = left
        y = top
        w = pane.width
        h = pane.height
        tint = palette.glass
        opacity = alpha
        image.eraseColor(palette.window)
        canvas.save()
        canvas.scale(columns.toFloat() / w, rows.toFloat() / h)
        // Dock có thể đang ẩn dưới màn hình khi đổi nền.
        canvas.translate(parent.translationX, parent.translationY)
        background.draw(canvas, pane)
        canvas.restore()
        image.getPixels(pixels, 0, columns, 0, 0, columns, rows)
        for (i in pixels.indices) {
            // Cùng độ mờ dọc với GlassFinish.bar.
            val factor = if (pane.glass === GlassStyle.MENU_BAR)
                ((1f - (i / columns + .5f) / rows) / .4f).coerceIn(0f, 1f) else 1f
            pixels[i] = Contrast.mix(pixels[i], tint, (alpha * factor).toInt())
        }
        changed(this)
    }

    fun region(start: Int, end: Int, top: Int = 0, bottom: Int = rows): IntArray {
        val span = end - start
        return IntArray(span * (bottom - top)) { pixels[(top + it / span) * columns + start + it % span] }
    }
}
