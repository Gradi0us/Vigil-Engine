package com.vigil.engine.ui.shell

import com.vigil.engine.destructiveAction
import com.vigil.engine.ui.kit.trashHasItems
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class AboutPanelTest {
    @get:Rule val temp = TemporaryFolder()

    @Test fun missingValuesAreNotDisplayed() {
        for (missing in listOf(null, "", " ", "unknown", " UNKNOWN ", "null", "N/A")) {
            assertNull(known(missing))
            assertNull(modelName("Vendor", missing))
            assertEquals("Model", modelName(missing, " Model "))
        }
    }

    @Test fun avoidsDuplicateBrandAndKeepsModelCase() {
        assertEquals("Brand X", modelName("BRAND", "Brand X"))
        assertEquals("Brand X", modelName("Brand", "X"))
    }

    @Test fun graphicsFallbackReadsPackedVersion() {
        assertNull(vulkanName(null))
        assertNull(vulkanName(0))
        assertEquals("Vulkan 1.3", vulkanName((1 shl 22) or (3 shl 12) or 74))
    }

    @Test fun destructiveLabelsAreExactInBothLanguages() {
        listOf("Gỡ", "Remove", "Xóa", "Delete", "Dọn", "Clear", "Buộc thoát", "Force quit")
            .forEach { assertTrue(it, destructiveAction(it)) }
        listOf("Xong", "OK", "Chép EXE", "Open anyway", "Close", "Delete.exe")
            .forEach { assertFalse(it, destructiveAction(it)) }
    }

    @Test fun binTracksMissingEmptyAndNonEmptyDirectories() {
        val folder = File(temp.root, "bin")
        assertFalse(trashHasItems(folder))
        assertTrue(folder.mkdir())
        assertFalse(trashHasItems(folder))
        val paper = File(folder, ".paper")
        assertTrue(paper.createNewFile())
        assertTrue(trashHasItems(folder))
        assertTrue(paper.delete())
        assertFalse(trashHasItems(folder))
    }
}
