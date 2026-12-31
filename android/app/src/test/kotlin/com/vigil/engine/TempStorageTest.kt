package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test
import java.io.File
import java.io.IOException

class TempStorageTest {
    private fun select(mode:String, local:Int, external:Int) =
        TempStorage.preferExternal(mode, local * TempStorage.GIB, external * TempStorage.GIB)

    @Test fun autoIsConservative() {
        assertTrue(select("auto", 2, 16))
        assertFalse(select("auto", 2, 4))
        assertFalse(select("auto", 15, 60))
        assertFalse(select("auto", 10, 9))
    }

    @Test fun explicitModesRespectGuards() {
        assertFalse(select("internal", 2, 16))
        assertFalse(select("external", 2, 0))
        assertTrue(select("external", 100, 5))
        assertFalse(select("unknown", 2, 16))
    }

    @Test fun disconnectedDriveDoesNotHideOtherCandidates() {
        val small = File("small")
        val large = File("large")
        val removed = File("removed")
        val candidates = TempStorage.rankedCaches(arrayOf(small, removed, null, File("offline"), large)) {
            when (it) {
                removed -> throw IOException("Drive removed")
                small -> 6 * TempStorage.GIB
                large -> 12 * TempStorage.GIB
                else -> null
            }
        }
        assertEquals(listOf(large, small), candidates)
    }
}
