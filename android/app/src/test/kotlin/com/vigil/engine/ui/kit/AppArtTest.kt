package com.vigil.engine.ui.kit

import java.awt.BasicStroke
import java.awt.Color
import java.awt.Graphics2D
import java.awt.LinearGradientPaint
import java.awt.RenderingHints
import java.awt.Shape
import java.awt.geom.Ellipse2D
import java.awt.geom.Path2D
import java.awt.geom.RoundRectangle2D
import java.awt.image.BufferedImage
import java.io.File
import javax.imageio.ImageIO
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

private class JvmArt(val g: Graphics2D) : AppArt<Shape>() {
    override fun path(build: Pen.() -> Unit) = Path2D.Float().also {
        build(object : Pen {
            override fun move(x: Float, y: Float) = it.moveTo(x, y)
            override fun line(x: Float, y: Float) = it.lineTo(x, y)
            override fun curve(a: Float, b: Float, c: Float, d: Float, x: Float, y: Float) =
                it.curveTo(a, b, c, d, x, y)
            override fun close() = it.closePath()
        })
    }
    override fun rect(x: Int, y: Int, w: Int, h: Int, r: Int) =
        RoundRectangle2D.Float(x.toFloat(), y.toFloat(), w.toFloat(), h.toFloat(), 2f*r, 2f*r)
    override fun oval(x: Int, y: Int, rx: Int, ry: Int) =
        Ellipse2D.Float(x - rx.toFloat(), y - ry.toFloat(), 2f*rx, 2f*ry)

    override fun paint(shape: Shape, colors: IntArray, x: Int, y: Int, endX: Int, endY: Int,
                       stroke: Float, dy: Float) {
        g.paint = if (colors.size == 1) Color(colors[0], true) else LinearGradientPaint(
            x.toFloat(), y.toFloat(), endX.toFloat(), endY.toFloat(),
            FloatArray(colors.size) { it.toFloat()/colors.lastIndex }, Array(colors.size) { Color(colors[it], true) })
        g.translate(0.0, dy.toDouble())
        if (stroke == 0f) g.fill(shape) else {
            g.stroke = BasicStroke(stroke, BasicStroke.CAP_ROUND, BasicStroke.JOIN_ROUND)
            g.draw(shape)
        }
        g.translate(0.0, -dy.toDouble())
    }
}

class AppArtTest {
    @Test fun sizesAndStates() {
        val kinds = AppIcon.Kind.entries + AppIcon.Kind.TRASH
        for (density in listOf(1.0, 3.5)) {
            val sizes = listOf(24, 40, 48, 74).map { (it*density + .5).toInt() }
            val gap = (10*density).toInt()
            val w = (sizes.last() + gap)*kinds.size
            val h = sizes.sum() + sizes.size*gap
            val page = BufferedImage(w, h*2, BufferedImage.TYPE_INT_RGB)
            val sheet = page.createGraphics()
            sheet.setRenderingHint(RenderingHints.KEY_INTERPOLATION, RenderingHints.VALUE_INTERPOLATION_BILINEAR)
            val seen = mutableSetOf<Int>()
            for (dark in listOf(false, true)) {
                var y = if (dark) h else 0
                sheet.color = if (dark) Color(0x212830) else Color(0xe4ebf2)
                sheet.fillRect(0, y, w, h)
                for (size in sizes) {
                    val pixels = ((if (size == sizes.last()) sizes[2] else size) * 1.55 + .5).toInt()
                    for ((i, kind) in kinds.withIndex()) {
                        val icon = BufferedImage(pixels, pixels, BufferedImage.TYPE_INT_ARGB)
                        val g = icon.createGraphics()
                        g.setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON)
                        g.setRenderingHint(RenderingHints.KEY_STROKE_CONTROL, RenderingHints.VALUE_STROKE_PURE)
                        g.scale(pixels/100.0, pixels/100.0)
                        JvmArt(g).draw(kind, dark, i == kinds.lastIndex)
                        g.dispose()
                        assertEquals(0, icon.getRGB(0, 0))
                        assertEquals(255, icon.getRGB(pixels/2, pixels/2) ushr 24)
                        if (size == sizes.first()) {
                            val argb = icon.getRGB(0, 0, pixels, pixels, null, 0, pixels)
                            assertTrue(seen.add(argb.contentHashCode()))
                        }
                        val column = w / kinds.size
                        sheet.drawImage(icon, i * column + (column - size)/2, y + gap/2, size, size, null)
                    }
                    y += size + gap
                }
            }
            sheet.dispose()
            System.getProperty("preview")?.let { ImageIO.write(page, "png", File(it, "icons-$density.png")) }
        }
    }
}
