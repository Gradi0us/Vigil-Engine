package com.vigil.engine.ui.apps

import com.vigil.engine.Program
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class GameTitleTest {
    @Test fun splitOnlyClearBoundaries() {
        assertEquals("Genshin Impact", splitTitle("GenshinImpact"))
        assertEquals("Portal 2", splitTitle("Portal2"))
        assertEquals("GTA 5 Online", splitTitle("GTA5Online"))
        assertEquals("VR Racing 2025", splitTitle("VRRacing2025"))
        assertEquals("Đường Đua 2", splitTitle("ĐườngĐua2"))
        for (name in listOf("Eldenring", "Openttd", "OpenTTD", "D3d11cube", "D3D11", "F1", "3D")) {
            assertEquals(name, splitTitle(name))
        }
    }

    @Test fun allowBothQueriesAndRespectCustomNames() {
        val game = Program("GenshinImpact", File("GenshinImpact.exe"))
        assertEquals("Genshin Impact", game.displayTitle)
        assertTrue(game.matchesTitle("Genshin Impact"))
        assertTrue(game.matchesTitle("genshinimpact"))
        assertEquals("MyName2", Program("MyName2", game.exe).displayTitle)
        assertEquals("GenshinImpact", game.name)
    }
}
