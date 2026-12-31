package com.vigil.engine

import java.io.File
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class LaunchReadinessTest {
    @get:Rule val tmp = TemporaryFolder()

    private fun sample(): File = tmp.newFile("Game Ứng dụng.EXE").apply {
        writeBytes(byteArrayOf(77, 90) + ByteArray(62))
    }

    @Test fun removableFileDisappears() {
        val game = sample()
        assertNull(LaunchReadiness.check(game))
        assertTrue(game.delete())
        assertEquals(LaunchReadiness.Failure.UNAVAILABLE, LaunchReadiness.check(game))
    }

    @Test fun sameSizeReplacementRechecked() {
        val game = sample()
        assertNull(LaunchReadiness.check(game))
        game.writeBytes(ByteArray(64))
        assertEquals(LaunchReadiness.Failure.BAD_HEADER, LaunchReadiness.check(game))
    }

    @Test fun incompleteCopy() {
        val game = sample()
        game.writeBytes(byteArrayOf(77, 90))
        assertEquals(LaunchReadiness.Failure.TRUNCATED, LaunchReadiness.check(game))
    }

    @Test fun jarDoesNotNeedMz() {
        val jar = tmp.newFile("Test.jar")
        jar.writeBytes(byteArrayOf(80, 75))
        assertNull(LaunchReadiness.check(jar))
    }

    @Test fun directoriesAreNotPrograms() {
        assertEquals(LaunchReadiness.Failure.UNAVAILABLE, LaunchReadiness.check(tmp.newFolder("Game.exe")))
    }

    @Test fun validProfileMasksUnchanged() {
        for (mask in 0..31) {
            assertEquals(mask, RuntimeProfiles.validatedMask(mask))
            assertEquals(mask, RuntimeProfiles.validatedMask(mask.toLong()))
        }
    }

    @Test fun damagedMaskNeverEnablesModules() {
        for (bad in listOf(-1, 32, 63, 0x10000001fL, Long.MAX_VALUE, "31", 31.5, null))
            assertEquals(0, RuntimeProfiles.validatedMask(bad))
    }
}
