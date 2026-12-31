package com.vigil.engine.ui.kit

import org.junit.Assert.assertTrue
import org.junit.Test

/** Ghi lại nét vẽ thay vì dựng ảnh: android.jar không có java.awt. Khung vẽ là 100 × 100. */
private class Record : AppArt<String>() {
    val points = ArrayList<Float>()
    val steps = ArrayList<String>()
    override fun path(build: Pen.() -> Unit): String {
        val out = StringBuilder()
        build(object : Pen {
            fun add(vararg v: Float) { points.addAll(v.toList()); out.append(v.joinToString(",")).append(';') }
            override fun move(x: Float, y: Float) = add(x, y)
            override fun line(x: Float, y: Float) = add(x, y)
            override fun curve(a: Float, b: Float, c: Float, d: Float, x: Float, y: Float) = add(a, b, c, d, x, y)
            override fun close() { out.append('z') }
        })
        return out.toString()
    }
    override fun rect(x: Int, y: Int, w: Int, h: Int, r: Int): String {
        listOf(x, y, x + w, y + h).forEach { points.add(it.toFloat()) }
        return "r$x,$y,$w,$h,$r"
    }
    override fun oval(x: Int, y: Int, rx: Int, ry: Int): String {
        listOf(x - rx, y - ry, x + rx, y + ry).forEach { points.add(it.toFloat()) }
        return "o$x,$y,$rx,$ry"
    }
    override fun paint(shape: String, colors: IntArray, x: Int, y: Int, endX: Int, endY: Int,
                       stroke: Float, dy: Float) {
        assertTrue(colors.isNotEmpty())
        steps.add("$shape|${colors.joinToString()}|$stroke")
    }
}

class AppArtTest {
    @Test fun everyIconIsDistinctAndInsideItsFrame() {
        val kinds = AppIcon.Kind.entries + AppIcon.Kind.TRASH
        val seen = HashSet<List<String>>()
        for (dark in listOf(false, true)) for ((i, kind) in kinds.withIndex()) {
            val art = Record().apply { draw(kind, dark, i == kinds.lastIndex) }
            assertTrue("$kind trống", art.steps.size > 2)
            assertTrue("$kind trùng hình", seen.add(art.steps))
            assertTrue("$kind tràn khung: ${art.points.min()}..${art.points.max()}",
                art.points.min() >= 0f && art.points.max() <= 100f)
        }
    }
}
