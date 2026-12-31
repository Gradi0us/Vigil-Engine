package com.vigil.engine.ui.shell

import com.vigil.engine.ui.apps.artworkHeight
import com.vigil.engine.ui.theme.Ui
import org.junit.Assert.*
import org.junit.Test

class WindowPlacementTest {
    private val screen = Box(0f, 28f, 900f, 430f)
    private val large = WindowLayout(screen, 330f, 176f, screen.copy(h = 360f))
    private val small = WindowLayout(screen.copy(w = 540f, h = 270f), 330f, 176f,
        screen.copy(w = 540f, h = 202f))

    @Test fun previewCentersBothOrientationsAndKeepsBadgeInside() {
        for ((w, h) in listOf(2800 to 1260, 480 to 480, 120 to 680, 1280 to 140)) {
            val preview = DockPreview(w, h, 161)
            with(preview) {
                assertEquals(w.toFloat() / h, image.w / image.h, .001f)
                assertEquals(slot, image.x + image.right, .001f)
                assertEquals(161f, image.y + image.bottom, .001f)
                assertTrue(image.x >= 0 && image.y >= 0)
                assertTrue(badgeX + badge <= slot && badgeY + badge <= 161f)
                assertTrue(badgeX < image.right && badgeY < image.bottom)
                assertTrue(badgeX + badge >= image.right && badgeY + badge >= image.bottom)
                if (w > h) assertTrue(image.w > 161f)
            }
        }
    }

    @Test fun temporaryInsetsNeverOverwriteThePreferredBox() {
        val saved = Box(80f, 50f, 740f, 320f)
        val original = saved.copy()
        val placement = WindowPlacement(700f, 326f, null, 24f, saved, false)
        repeat(5) {
            assertEquals(small.initialArea, placement.normal(small))
            assertEquals(original, placement.normal(large))
            assertEquals(original, saved)
        }
        assertEquals("ui.windows.v2", Ui.WINDOWS)
    }

    @Test fun dragAndOneAxisResizePreserveTheOtherDimensionsOnReopen() {
        val placement = WindowPlacement(700f, 326f, null, 24f, null, false)
        val moved = placement.change(placement.normal(small).copy(y = 42f), false, false)
        assertEquals(Box(0f, 42f, 700f, 326f), moved)
        val resized = placement.change(placement.normal(small).copy(w = 440f), true, false)
        val saved = Placements.decode(Placements.encode(mapOf("settings" to resized)))
        val reopened = WindowPlacement(700f, 326f, null, 24f, saved["settings"], false)
        assertEquals(Box(0f, 42f, 440f, 326f), reopened.normal(large))
    }

    @Test fun zoomPreservesRestorePositionEvenWhenInsetsForcedBothAxes() {
        val saved = Box(80f, 50f, 740f, 320f)
        val placement = WindowPlacement(700f, 326f, null, 24f, saved, false)
        val restore = placement.change(placement.normal(small), false, false, move = false)
        assertEquals(saved, restore)
        assertEquals(saved, placement.normal(large))
    }

    @Test fun zoomThenRestoreNeverCoversTheDock() {
        val placement = WindowPlacement(500f, 326f, null, 24f, null, false)
        val before = placement.normal(small)
        placement.change(before, false, false, move = false)
        assertEquals(before, placement.normal(small))
        placement.change(before.copy(x = 20f), false, false)
        assertTrue(placement.normal(small).h <= small.initialArea.h)
        placement.change(before.copy(h = 260f), false, true)
        assertEquals(260f, placement.normal(small).h, 0f)
    }

    @Test fun libraryUsesHeightAboveDockUntilResized() {
        val library = WindowPlacement(674f, 264f, null, 24f, null, true)
        for (layout in listOf(large, small, large)) {
            val box = library.normal(layout)
            assertEquals(layout.initialArea.y, box.y, 0f)
            assertEquals(layout.initialArea.bottom, box.bottom, 0f)
        }
        library.change(library.normal(small).copy(h = 185f), false, true)
        assertEquals(185f, library.normal(large).h, 0f)
    }

    @Test fun firstRowReservesMeasuredTitleAndPadding() {
        for (height in listOf(110, 146, 174, 300)) for (title in listOf(18, 28, 42)) {
            val art = artworkHeight(144, height, 12, title)
            assertTrue(art + 12 + title <= height)
            assertEquals(minOf(144, height - title - 12), art)
        }
        assertEquals(1, artworkHeight(144, 0, 12, 24))
    }
}
