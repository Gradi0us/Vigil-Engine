package com.vigil.engine.ui.shell

import org.junit.Assert.*
import org.junit.Test

class DockGestureTest {
    @Test fun samplesAcrossBatchedEventsAndRepeatedTimestamps() {
        val path = DockTrack()
        for (i in 1..30) path.add(i * 4L, i * 10f)
        assertEquals(150f, path.at(0L), 0f)
        assertEquals(255f, path.at(102L), .001f)
        path.add(120L, 290f)
        path.add(121L, 270f)
        assertEquals(290f, path.at(120L), 0f)
        assertEquals(270f, path.at(128L), 0f)
        path.reset()
        path.add(3L, 11f)
        assertEquals(11f, path.at(2L), 0f)
    }

    @Test fun lensPreservesSpacingAndTracksGlassEdges() {
        val centers = FloatArray(10) { 26f + it * 52f }
        val wave = DockLens(10).apply { slots.fill(46) }
        for (x in 0..520) {
            wave.solve(centers, x.toFloat(), 52, 1f, 200f, 0f, 520f)
            var edge = -wave.extra / 2
            for (i in centers.indices) {
                val radius = 23 * wave.scale[i]
                val center = centers[i] + wave.shift[i]
                assertEquals(if (i == 0) 3f else 6f, center - radius - edge, .001f)
                edge = center + radius
            }
            assertEquals(517f + wave.extra / 2, edge, .001f)
        }
    }

    @Test fun wideThumbnailKeepsBothGapsDuringMagnification() {
        val centers = floatArrayOf(26f, 88f, 150f)
        val wave = DockLens(3)
        wave.slots[0] = 46
        wave.slots[1] = 66
        wave.slots[2] = 46
        for (x in 0..176) {
            wave.solve(centers, x.toFloat(), 52, 1f, 200f, 0f, 176f)
            var edge = -wave.extra / 2
            for (i in centers.indices) {
                val radius = wave.slots[i] * wave.scale[i] / 2
                val center = centers[i] + wave.shift[i]
                assertEquals(if (i == 0) 3f else 6f, center - radius - edge, .001f)
                edge = center + radius
            }
            assertEquals(173f + wave.extra / 2, edge, .001f)
        }
    }

    @Test fun indicatorFollowsTranslatedCellOnScaledGlass() {
        assertEquals(20, dockSample(40f, 200, 1f, 100))
        assertEquals(30, dockSample(40f, 200, 1.5f, 100))
        assertEquals(70, dockSample(160f, 200, 1.5f, 100))
        assertEquals(0, dockSample(-70f, 200, 1.5f, 100))
        assertEquals(99, dockSample(250f, 200, 1.5f, 100))
    }

    @Test fun lensIsContinuousAcrossCellBoundariesAndCosineEndpoints() {
        val centers = FloatArray(15) { 26f + it * 52f }
        val wave = DockLens(15).apply { slots.fill(46) }
        assertEquals(1.5f, dockScale(1.25f, 1f), .00001f)
        for (room in listOf(0f, 45f, 350f)) for (x in 0..780 step 26) {
            wave.solve(centers, x - .001f, 52, 1f, room, 0f, 780f)
            val before = wave.shift.copyOf()
            wave.solve(centers, x + .001f, 52, 1f, room, 0f, 780f)
            assertTrue(wave.extra <= room)
            for (i in centers.indices) assertEquals(before[i], wave.shift[i], .004f)
        }
    }

    @Test fun holdThenMoveIsDifferentFromScrubbingOrHoldingStill() {
        val press = IconPress(8)
        press.down(0f, 0f, 100L, false)
        press.track(4f, 4f, 399L)
        assertFalse(press.menu(399L))
        assertTrue(press.menu(400L))
        press.track(9f, 0f, 400L)
        assertTrue(press.dragging)
        assertFalse(press.menu(401L))
        press.down(0f, 0f, 100L, false)
        press.track(9f, 0f, 399L)
        press.track(0f, 0f, 999L)
        assertFalse(press.dragging)
        assertFalse(press.menu(999L))
        press.down(0f, 0f, 100L, true)
        press.track(9f, 0f, 101L)
        assertTrue(press.dragging)
    }

    @Test fun sparseGridRoundTripsByPathAndPushesOnlyAdjacentTiles() {
        val keys = listOf("a:1", "b:2", "c:3", "d:4")
        fun grid() = DesktopGrid(4, 800, 200, 1f)
        val slots = IconSlots(grid(), keys, emptySet())
        slots.move(0, 3)
        assertArrayEquals(intArrayOf(3, 0, 1, 2), slots.preview)
        slots.move(3, 1)
        assertArrayEquals(intArrayOf(0, 2, 3, 1), slots.preview)
        slots.move(0, 11)
        val saved = slots.save(keys, emptySet())
        val again = IconSlots(grid(), keys.reversed(), saved)
        assertArrayEquals(intArrayOf(3, 2, 1, 11), again.home)
        assertEquals(6 * 88, again.grid.width)
        again.move(0, -1)
        assertArrayEquals(again.home, again.preview)
        assertEquals(4, IconSlots(DesktopGrid(4, 176, 172, 1f), keys, saved).home.distinct().size)
    }

    @Test fun gridCentersRoundTripAtEveryScaleOnVivo() {
        for (percent in 75..150) {
            val g = DesktopGrid(15, 2478, 850, 3.5f, percent / 100f)
            assertTrue(g.cellWidth >= 154 && g.cellHeight >= 154)
            for (i in 0 until g.size) {
                assertEquals(i, g.hit(g.width - g.x(i) - g.cellWidth / 2f, g.y(i) + g.cellHeight / 2f))
            }
            assertEquals(-1, g.hit(1f, -1f))
            assertEquals(-1, g.hit(1f, 850f))
        }
    }

    @Test fun cancelledOrExternalDragNeverRemovesAnEntry() {
        assertEquals(IconAction.RETURN, iconAction(false, true, true, true))
        assertEquals(IconAction.RETURN, iconAction(false, false, false, true))
        assertEquals(IconAction.RETURN, iconAction(true, false, false, false))
        assertEquals(IconAction.UNPIN, iconAction(true, false, false, true))
        assertEquals(IconAction.CONFIRM, iconAction(true, true, true, false))
        assertEquals(IconAction.CONFIRM, iconAction(true, true, true, true))
        assertEquals(IconAction.INSERT, iconAction(true, true, false, false))
    }

    @Test fun dockInsertWorksInBothDirectionsWithoutDuplicates() {
        val pins = mutableListOf("one", "two", "three")
        insertBefore(pins, "one", "three")
        assertEquals(listOf("two", "one", "three"), pins)
        insertBefore(pins, "three", "two")
        assertEquals(listOf("three", "two", "one"), pins)
        insertBefore(pins, "three", null)
        insertBefore(pins, "four", "one")
        assertEquals(listOf("two", "four", "one", "three"), pins)
    }

    @Test fun shiftedTrashStaysSelectedWhileTheGapCloses() {
        assertFalse(overTrash(380f, 400f, 25f, 50, false))
        assertTrue(overTrash(440f, 400f, 25f, 50, false))
        assertTrue(overTrash(440f, 400f, 0f, 50, true))
        assertFalse(overTrash(370f, 400f, 0f, 50, true))
    }
}
