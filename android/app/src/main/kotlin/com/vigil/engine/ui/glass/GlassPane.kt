package com.vigil.engine.ui.glass

import android.content.Context
import android.graphics.Canvas
import android.graphics.Outline
import android.graphics.Paint
import android.graphics.RectF
import android.view.View
import android.view.ViewOutlineProvider
import android.widget.FrameLayout
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Ui

/** Thứ nằm sau kính. draw() vẽ lại cảnh vào canvas đã dời gốc về góc trên trái của tấm kính. */
interface Backdrop {
    /** Tăng mỗi khi cảnh đổi; kính chỉ tính lại khi số này hoặc vị trí của kính đổi. */
    val version: Int
    fun draw(canvas: Canvas, pane: View)
    fun attach(pane: View) {}
    fun detach(pane: View) {}
}

/** Khung ghi mọi con của nó thành một lớp GPU để kính nằm NGOÀI khung (vẽ sau) dùng lại. BẢN TẠM: chưa ghi. */
open class BackdropSource(c: Context) : FrameLayout(c), Backdrop {
    override var version = 0; protected set
    override fun draw(canvas: Canvas, pane: View) {}
}

/** Kiểu kính, đơn vị dp. solid: phần sắc phủ thêm vào mức đục người dùng chọn. */
class GlassStyle(val radius: Float, val blur: Float, val saturate: Float, val rim: Float, val bend: Float, val solid: Float, val shadow: Float) {
    companion object {
        val DOCK = GlassStyle(Dim.DOCK_R, 14f, 1.5f, 14f, 20f, -.18f, 12f)
        val MENU_BAR = GlassStyle(0f, 18f, 1.5f, 0f, 0f, -.35f, 0f)
        val MENU = GlassStyle(Dim.MENU_R, 24f, 1.6f, 8f, 10f, .12f, 16f)
        val PANEL = GlassStyle(20f, 26f, 1.6f, 14f, 18f, .05f, 18f)      // Trung tâm điều khiển, Spotlight, thông báo
        val SIDEBAR = GlassStyle(0f, 30f, 1.4f, 0f, 0f, .2f, 0f)
        val TOOLBAR = GlassStyle(0f, 20f, 1.4f, 0f, 0f, .22f, 0f)
        val KNOB = GlassStyle(999f, 2f, 1.3f, 6f, 10f, -.5f, 4f)
    }
}

/** Tấm kính. Con của nó nằm trên kính. BẢN TẠM: chỉ có sắc phủ và viền; G1b thay phần vẽ, giữ nguyên các hàm công khai. */
open class GlassPane(c: Context, val glass: GlassStyle, vararg val behind: Backdrop) : FrameLayout(c) {
    /** Góc hiện tại, px. Hiệu ứng bung đổi liên tục. */
    var radius = Ui.dp(c, glass.radius); set(v) { if (field != v) { field = v; invalidateOutline(); invalidate() } }
    /** Vùng kính trong view, px; null là cả view. Dock và hiệu ứng bung dùng. */
    var area: RectF? = null; set(v) { field = v; invalidateOutline(); invalidate() }
    /** 0..1: sáng lên và bẻ cong rõ hơn khi chạm. */
    var press = 0f; set(v) { if (field != v) { field = v; invalidate() } }
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    init {
        setWillNotDraw(false); elevation = Ui.dp(c, glass.shadow); clipToOutline = true
        outlineProvider = object : ViewOutlineProvider() { override fun getOutline(v: View, o: Outline) {
            val r = bounds(); o.setRoundRect(r.left.toInt(), r.top.toInt(), r.right.toInt(), r.bottom.toInt(), corner(r)) } }
    }
    protected fun bounds() = area ?: RectF(0f, 0f, width.toFloat(), height.toFloat())
    protected fun corner(r: RectF) = radius.coerceAtMost(minOf(r.width(), r.height()) / 2)
    override fun onDraw(canvas: Canvas) {
        val r = bounds(); val k = corner(r); val col = Ui.colors(context)
        val a = (Ui.glassAmount(context) + glass.solid).coerceIn(.08f, .97f)
        paint.style = Paint.Style.FILL; paint.color = col.glass and 0xFFFFFF or ((a * 255).toInt() shl 24)
        canvas.drawRoundRect(r, k, k, paint)
        paint.style = Paint.Style.STROKE; paint.strokeWidth = Ui.dp(context, .5f); paint.color = col.edge
        canvas.drawRoundRect(r, k, k, paint)
    }
}
