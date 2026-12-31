package com.vigil.engine

import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class GameResolutionTest {
    @get:Rule val files = TemporaryFolder()

    private fun profile(path: String = "a/game.exe") = GameResolution(files.root, files.root.resolve(path))

    @Test fun separatePathsAndReset() {
        val first = profile()
        val second = profile("b/game.exe")
        assertNull(first.read())
        first.save("960x540")
        assertNull(second.read())
        second.save("1600x900")
        assertEquals("960x540", profile().read())
        first.save(null)
        assertNull(profile().read())
        assertEquals("1600x900", second.read())
    }

    @Test fun invalidSizeFallsBackToCurrentSettings() {
        val game = profile()
        game.save("1280x720")
        val setting = files.root.listFiles()!!.single()
        for (bad in listOf("", "1x1", "9999x9999", "1280x720\n", "960x540\nVIGIL_FRAME=0")) {
            assertThrows(IllegalArgumentException::class.java) { game.save(bad) }
            setting.writeText(bad)
            val env = mutableMapOf("VIGIL_SCREEN" to "1440x810")
            assertFalse(game.prepare(env) { error("must inherit") })
            assertEquals(mapOf("VIGIL_SCREEN" to "1440x810"), env)
        }
    }

    @Test fun fixedShapeAndOpticsUseGameBaseOnce() {
        val game = profile()
        game.save("1280x720")
        val opts = "cao;he.driver=1;hinh.optics=4;hinh.tile=75"
        val env = mutableMapOf("VIGIL_SCREEN" to "1920x1080", "VIGIL_FRAME" to "2", "VIGIL_OPT" to opts)
        assertTrue(game.prepare(env) { error("must keep 16:9") })
        assertEquals(mapOf("VIGIL_SCREEN" to "960x540", "VIGIL_OPTICS_BASE" to "1280x720",
            "VIGIL_FRAME" to "2", "VIGIL_OPT" to opts), env)
        game.save(null)
        val inherited = mutableMapOf("VIGIL_SCREEN" to "1920x1080", "VIGIL_OPT" to opts)
        assertFalse(game.prepare(inherited) { error("must inherit") })
        assertEquals("1920x1080", inherited["VIGIL_OPTICS_BASE"])
        assertEquals("1440x810", inherited["VIGIL_SCREEN"])
    }

    @Test fun deviceShapeUsesSavedHeightAndRespectsEngineLimit() {
        val game = profile()
        game.save("960x540")
        for (frame in listOf("0", "1")) {
            val env = mutableMapOf("VIGIL_SCREEN" to "2400x1080", "VIGIL_FRAME" to frame)
            assertTrue(game.prepare(env) { high -> assertEquals(540, high); "1200x540" })
            assertEquals("1200x540", env["VIGIL_SCREEN"])
            assertFalse("VIGIL_OPTICS_BASE" in env)
            assertTrue(game.prepare(env) { "8200x540" })
            assertEquals("960x540", env["VIGIL_SCREEN"])
        }
    }
}
