package com.vigil.engine.ui.kit

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** Ghi lại nét vẽ thay vì dựng ảnh: android.jar không có java.awt. Khung vẽ là 100 × 100. */
private class Record : AppArt<String>() {
    val points = ArrayList<Float>()
    val steps = ArrayList<String>()
    val fills = linkedMapOf<String, IntArray>()
    val strokes = linkedMapOf<String, IntArray>()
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
        if (stroke == 0f) fills[shape] = colors else strokes[shape] = colors
        steps.add("$shape|${colors.joinToString()}|$stroke")
    }
}

class AppArtTest {
    @Test fun opaqueTilesKeepTheirHueAndHaveNoWhiteSideBorder() {
        val tile = Record().apply { tile(-1, -1, false) {} }.fills.keys.single()
        for (kind in AppIcon.Kind.entries) {
            val day = Record().apply { draw(kind, false, false) }
            val night = Record().apply { draw(kind, true, false) }
            if (kind == AppIcon.Kind.TRASH) {
                assertTrue(tile !in day.fills && tile !in night.fills)
                continue
            }
            val light = day.fills.getValue(tile)
            val dark = night.fills.getValue(tile)
            assertEquals(light.size, dark.size)
            for (i in light.indices) {
                assertEquals(255, light[i] ushr 24)
                assertEquals(255, dark[i] ushr 24)
                for (shift in listOf(0, 8, 16)) {
                    val a = light[i] ushr shift and 255
                    val b = dark[i] ushr shift and 255
                    assertTrue(b <= a && b >= a * .92f - .5f)
                }
            }
            val edge = day.strokes.getValue(tile)
            assertEquals(0, edge[edge.size / 2] ushr 24)
        }
    }

    @Test fun launcherHasNineDifferentColors() {
        val grid = Record().apply { draw(AppIcon.Kind.APPS, false, false) }
        val cells = grid.fills.filterKeys { it.startsWith("r") }
        assertEquals(9, cells.size)
        assertEquals(9, cells.values.map { it.last() }.distinct().size)
    }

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
