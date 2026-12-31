package com.vigil.engine

import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class DemoGameTest {
    @get:Rule val home = TemporaryFolder()
    private fun sample() = ByteArray(80).apply { this[0] = 77; this[1] = 90 }

    @Test fun playableWithoutArgumentsAndNoChangeToLibrary() {
        val games = home.newFolder("games")
        val other = games.resolve("Beacon Bay.exe").apply { writeText("user") }
        val program = DemoGame.extract(home.root, sample())
        assertTrue(program.args.isEmpty())
        assertEquals("Beacon Bay", program.name)
        assertEquals("user", other.readText())
        assertArrayEquals(sample(), program.exe.readBytes())
        assertEquals(program.exe, DemoGame.extract(home.root, sample()).exe)
    }
    @Test fun freshAssetReplacesOnlyThePrivateCopy() {
        val first = DemoGame.extract(home.root, sample()).exe
        val save = first.parentFile!!.resolve("other.sav").apply { writeText("saved") }
        val next = sample().apply { this[63] = 1 }
        assertArrayEquals(next, DemoGame.extract(home.root, next).exe.readBytes())
        assertEquals("saved", save.readText())
        assertFalse(first.parentFile!!.listFiles()!!.any { it.extension == "part" })
    }
    @Test fun missingOrDamagedHeaderCannotReplaceGame() {
        val file = DemoGame.extract(home.root, sample()).exe
        for (bytes in listOf(byteArrayOf(), ByteArray(80))) {
            assertTrue(runCatching { DemoGame.extract(home.root, bytes) }.isFailure)
        }
        assertArrayEquals(sample(), file.readBytes())
    }
}
