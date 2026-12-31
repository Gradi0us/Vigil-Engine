package com.vigil.engine.ui.shell

import com.vigil.engine.ui.apps.ShelfOrder
import org.junit.Assert.*
import org.junit.Test
import com.vigil.engine.ui.apps.DesktopFiles
import org.junit.rules.TemporaryFolder
import org.junit.Rule

class DesktopMathTest {
    @get:Rule val tmp = TemporaryFolder()

    @Test fun refusesPathsAndInvalidFileNames() {
        listOf("", " ", ".", "..", "a/b", "d:e", "x\\y", "a?b", "x\u0000").forEach {
            assertFalse(it, DesktopFiles.valid(it))
        }
        assertTrue(DesktopFiles.valid("Ván chơi 5.sav"))
    }

    @Test fun copyAndMoveNeverReplaceAnExistingSave() {
        val src = tmp.newFile("slot.2.sav").apply { writeText("new") }
        val to = tmp.newFolder("saves")
        to.resolve(src.name).writeText("old")
        DesktopFiles.transfer(src, to, false)
        assertEquals("old", to.resolve(src.name).readText())
        assertEquals("new", to.resolve("slot.2 (2).sav").readText())
        assertTrue(src.exists())
        DesktopFiles.transfer(src, to, true)
        assertFalse(src.exists())
        val moved = to.resolve("slot.2 (3).sav")
        assertEquals("new", moved.readText())
        DesktopFiles.transfer(moved, to, true)
        assertEquals(3, to.list()!!.size)
    }

    @Test fun rejectsCopyIntoDescendantAndKeepsSource() {
        val src = tmp.newFolder("save")
        val child = src.resolve("child").apply { mkdir() }
        child.resolve("score").writeText("42")
        assertThrows(IllegalArgumentException::class.java) { DesktopFiles.transfer(src, child, true) }
        val dst = tmp.newFolder("dst")
        DesktopFiles.transfer(src, dst, false)
        DesktopFiles.remove(dst.resolve("save").toPath())
        assertTrue(dst.list()!!.isEmpty())
        assertEquals("42", child.resolve("score").readText())
    }

    @Test fun scaleHasCompactSymmetricSupport() {
        assertEquals(1.55f, dockScale(0f, .55f), .001f)
        assertEquals(1f, dockScale(3f, 1f), .001f)
        assertEquals(1f, dockScale(0f, 0f), .001f)
        assertEquals(dockScale(.8f, .7f), dockScale(-.8f, .7f), .001f)
        assertTrue(dockScale(.5f, .7f) > dockScale(1.5f, .7f))
    }
    @Test fun parsesNativeTitleAndBits() {
        val w = Win.parse("4294967295\t7\t13\t-1\t2\t90\t89\tGame\tA")!!
        assertEquals(-1, w.h)
        assertTrue(w.full && w.active && !w.small)
        assertEquals("Game\tA", w.title)
        assertFalse(w.copy(state = 3).active)
        assertNull(Win.parse("4\t\t2"))
    }
    @Test fun pinAndReorderAreStable() {
        val s = ShelfOrder()
        s.move(s.pins, "a", -10)
        s.move(s.pins, "b", 100)
        s.move(s.pins, "a", 1)
        assertEquals(listOf("b", "a"), s.pins)
        repeat(50) { s.promote(it.toString()) }
        s.promote("30")
        assertEquals(32, s.recent.distinct().size)
        assertEquals("30", s.recent.first())
    }
}
