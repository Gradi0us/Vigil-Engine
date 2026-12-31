package com.vigil.engine.ui.shell

import com.vigil.engine.ui.motion.GenieMesh
import com.vigil.engine.ui.motion.Spring
import com.vigil.engine.ui.motion.Springs
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WindowLayoutTest {
    private val area = Box(0f, 28f, 800f, 332f)
    private val layout = WindowLayout(area, 336f, 176f)

    @Test fun snapAndPreviewShareBounds() {
        assertEquals(Snap.NONE, layout.edge(15f, 40f, 8f))
        assertEquals(Snap.LEFT, layout.edge(-10f, 200f, 8f))
        assertEquals(Snap.RIGHT, layout.edge(792f, 50f, 8f))
        assertEquals(Snap.FULL, layout.edge(0f, 36f, 8f))
        assertEquals(area, layout.target(Snap.FULL, Box()))
        val odd = WindowLayout(Box(0f, 28f, 801f, 332f), 336f, 176f)
        val left = odd.target(Snap.LEFT, Box())
        val right = odd.target(Snap.RIGHT, Box())
        assertEquals(left.right, right.x)
        assertEquals(801f, right.right)
    }

    @Test fun resizingAnchorsOppositeEdge() {
        val original = Box(100f, 80f, 600f, 260f)
        val out = Box()
        layout.resize(original, -1, -1, 999f, 999f, out)
        assertEquals(Box(364f, 164f, 336f, 176f), out)
        layout.resize(original, 1, 1, 999f, 999f, out)
        assertEquals(Box(100f, 80f, 700f, 280f), out)
        layout.resize(original, 0, -1, 80f, -999f, out)
        assertEquals(Box(100f, 28f, 600f, 312f), out)
    }

    @Test fun clampsFlingAndScreenChanges() {
        assertEquals(area, layout.fit(Box(-5f, -90f, 2000f, 500f)))
        assertEquals(Box(464f, 184f, 336f, 176f), layout.fit(Box(9999f, 800f, 2f, 1f)))
        val tiny = WindowLayout(Box(0f, 28f, 299f, 110f), 336f, 176f)
        assertEquals(Box(0f, 28f, 299f, 110f), tiny.fit(area.copy()))
    }

    @Test fun gridFitsAndCentersLastRow() {
        val screen = Box(8f, 28f, 784f, 268f)
        for (n in 0..32) {
            val grid = WindowGrid(n, screen, 8f, 20f)
            assertEquals(n, grid.cells.size)
            for ((i, cell) in grid.cells.withIndex()) {
                assertTrue(cell.x >= screen.x && cell.right <= screen.right)
                assertTrue(cell.y >= screen.y && cell.bottom <= screen.bottom)
                assertTrue(grid.move(i, 0, 1) in 0 until n)
                assertTrue(grid.move(i, -1, 0) in 0 until n)
                for (j in 0 until i) {
                    val other = grid.cells[j]
                    assertTrue(other.right <= cell.x || other.bottom <= cell.y)
                }
            }
        }
        val three = WindowGrid(3, screen, 8f, 20f)
        assertEquals(2, three.columns)
        assertEquals(400f, three.cells.last().let { it.x + it.w / 2 })
        assertEquals(2, three.move(1, 0, 1))
    }

    @Test fun guestTakesFocusAndHiddenWindowsKeepTheirOrder() {
        val s = WindowOrder()
        for (id in listOf("a", "b", "c")) s.show(id)
        assertEquals("c", s.front)
        assertEquals("a", s.cycle())
        s.show("a")
        s.hide("c", State.MINIMIZED)
        s.guest = true
        s.hide("a", State.BEHIND)
        assertNull(s.front)
        assertNull(s.cycle())
        assertEquals(listOf("b", "c", "a"), s.ids)
        s.show("c")
        assertEquals("c", s.front)
        s.hide("c", State.CLOSING)
        assertEquals("b", s.front)
        s.remove("c")
        s.show("a")
        assertEquals(listOf("b", "a"), s.ids)
    }

    @Test fun placementsRoundTripAndRejectDamage() {
        val items = mapOf("f|i:le" to area, "tệp" to Box(11.5f, 31f, 407f, 275f))
        val encoded = Placements.encode(items)
        assertEquals(items, Placements.decode(encoded))
        for (bad in listOf("", "?", encoded.dropLast(1), "999:a", "1:x0,1,NaN,3|",
            "1:x0,0,-8,4|", "1:x0,Infinity,8,8|", "1:x0,0,0,0|")) {
            assertTrue(Placements.decode(bad).isEmpty())
        }
    }

    @Test fun reversingScaleAndMeshAtTenFiftyNinetyPreservesPoseAndSpeed() {
        val dock = Box(302f, 300f, 46f, 46f)
        val mesh = GenieMesh()
        fun draw(t: Float) = mesh.update(t, area.x, area.y, area.w, area.h, dock.x, dock.y, dock.w, dock.h)
        for (fraction in listOf(.1f, .5f, .9f)) for (end in listOf(0f, 1f)) {
            val spring = Spring(Springs.MINIMIZE.response, Springs.MINIMIZE.damping)
            spring.snap(fraction)
            spring.to(1f - end, if (end == 0f) 1f else -1f)
            val pose = Box().mix(area, dock, spring.value)
            draw(spring.value)
            val before = mesh.vertices.copyOf()
            val speed = spring.velocity
            spring.to(end)
            assertEquals(speed, spring.velocity)
            assertEquals(pose, Box().mix(area, dock, spring.value))
            draw(spring.value)
            assertTrue(before.contentEquals(mesh.vertices))
            repeat(150) { spring.advance(1.0 / 60) }
            assertFalse(spring.running)
            assertEquals(end, spring.value)
            assertEquals(if (end == 0f) area else dock, Box().mix(area, dock, spring.value))
        }
    }
}
