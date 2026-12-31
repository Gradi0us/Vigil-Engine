package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

class DotNetTest {
    private fun pack(vararg rows: Pair<String, String>): ByteArray {
        val out = ByteArrayOutputStream()
        ZipOutputStream(out).use { z -> for ((name, body) in rows) { z.putNextEntry(ZipEntry(name)); z.write(body.toByteArray()); z.closeEntry() } }
        return out.toByteArray()
    }

    private fun inTemp(body: (File) -> Unit) {
        val dir = Files.createTempDirectory("dotnet-test").toFile()
        try { body(dir) } finally { dir.deleteRecursively() }
    }

    @Test fun versionComesFromTheFirstEntry() {
        assertEquals("11.3.0-ab12", DotNet.versionOf(pack("VERSION" to "11.3.0-ab12\n", "a" to "b").inputStream()))
        assertNull(DotNet.versionOf(pack("a" to "b", "VERSION" to "1").inputStream()))
        assertNull(DotNet.versionOf(pack("VERSION" to "../c").inputStream()))
        assertNull(DotNet.versionOf(ByteArray(0).inputStream()))
    }

    @Test fun unpackKeepsLinksAndDropsOldVersions() = inTemp { base ->
        File(base, "old/bin").mkdirs()
        File(base, "new.tmp/half").mkdirs()
        val to = File(base, "new")
        DotNet.unpack(pack("VERSION" to "new", "lib/gac/A.dll" to "body", "LINKS" to "lib/4.5/A.dll\tlib/gac/A.dll\n").inputStream(), to, 0)
        assertEquals(listOf("new"), base.list()!!.toList())
        assertTrue(Files.isSymbolicLink(File(to, "lib/4.5/A.dll").toPath()))
        assertEquals("body", File(to, "lib/4.5/A.dll").readText())
        assertFalse(File(to, "LINKS").exists())
    }

    @Test fun badPackagesLeaveTheOldVersionAlone() = inTemp { base ->
        File(base, "old").mkdirs()
        val to = File(base, "new")
        for (bad in listOf(pack("VERSION" to "new", "a" to "b"), pack("../x" to "b", "LINKS" to ""),
            pack("a" to "b", "LINKS" to "c\t../../old\n"), pack("a" to "b", "LINKS" to "c\tmissing\n"))) {
            assertThrows(IOException::class.java) { DotNet.unpack(bad.inputStream(), to, 0) }
            assertEquals(listOf("old"), base.list()!!.toList())
        }
        assertThrows(IOException::class.java) { DotNet.unpack(pack("a" to "b", "LINKS" to "").inputStream(), to, Long.MAX_VALUE) }
    }
}
