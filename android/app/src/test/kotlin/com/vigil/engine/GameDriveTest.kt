package com.vigil.engine

import java.io.File
import java.io.IOException
import java.nio.file.Files
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class GameDriveTest {
    @get:Rule val home = TemporaryFolder()
    private val files get() = home.root.resolve("files").apply { mkdirs() }
    private val cache get() = home.root.resolve("cache").apply { mkdirs() }
    private val a get() = home.root.resolve("one/Game.exe")
    private val b get() = home.root.resolve("two/Game.exe")

    @Test fun originalIsDefaultAndChangingBindingDoesNotMoveFiles() {
        val base = GameDrive.read(files, a)
        assertEquals(0, base.slot)
        assertEquals(File(files, "c").canonicalFile, base.root(files))
        val existing = base.root(files).resolve("registry")
        existing.writeText("original")
        GameDrive(2).save(files, a)
        val current = GameDrive.read(files, a)
        assertEquals(2, current.slot)
        assertEquals(0, GameDrive.read(files, b).slot)
        val other = current.root(files).resolve("registry").apply { writeText("private") }
        current.save(files, b)
        GameDrive(0).save(files, a)
        assertEquals("original", GameDrive.read(files, a).root(files).resolve("registry").readText())
        assertEquals(other, GameDrive.read(files, b).root(files).resolve("registry"))
        assertEquals("private", other.readText())
    }

    @Test fun pathsAndSaveFoldersBelongToTheSelectedDrive() {
        val drives = GameDrive.SLOTS.map { GameDrive(it) }
        assertEquals(drives.size, drives.map { it.root(files) }.distinct().size)
        assertEquals(drives.size, drives.map { it.tmp(cache) }.distinct().size)
        assertEquals(drives.size, drives.map { it.ledger(files) }.distinct().size)
        for (drive in drives) {
            assertEquals(drive.root(files).resolve("Users/vigil/Saved Games"), drive.userFolder(files, "Saved Games"))
            assertTrue(drive.ledger(files).parentFile == drive.root(files).parentFile)
        }
    }

    @Test fun environmentKeepsSharedSettingsAndPartitionsPrivateTemp() {
        val common = mutableMapOf("VIGIL_RUN" to "/shared", "VG_TEMP_DIR" to "/external",
            "VGENV_TEMP" to "D:\\TEMP", "VGENV_TMP" to "D:\\TMP", "VIGIL_SCREEN" to "1280x720",
            "VGENV_Temp" to "D:\\Temp", "VGENV_tmp" to "D:\\tmp", "VGENV_TEMPLATE" to "keep")
        val env = common.toMutableMap()
        GameDrive(0).prepare(files, cache, env)
        assertEquals(common, env)
        val drive = GameDrive(3)
        drive.prepare(files, cache, env)
        assertEquals(mapOf("VIGIL_SCREEN" to "1280x720", "VGENV_TEMPLATE" to "keep", "VIGIL_ROOT" to drive.root(files).path,
            "HOME" to drive.tmp(cache).path, "TMPDIR" to drive.tmp(cache).path), env)
    }

    @Test fun damagedSelectionAndSymlinksNeverFallBack() {
        for (slot in listOf(-1,5,Int.MAX_VALUE)) assertThrows(IllegalArgumentException::class.java) { GameDrive(slot) }
        GameDrive(1).save(files, a)
        val selection = files.listFiles()!!.single()
        for (bad in listOf("", "99", "x", "1\n", "../", "9")) {
            selection.writeText(bad)
            assertThrows(IOException::class.java) { GameDrive.read(files, a) }
        }
        GameDrive(3).save(files, a)
        assertEquals(3, GameDrive.read(files, a).slot)
        assertEquals(0, GameDrive.read(files, File("game.jar")).slot)
    }

    @Test fun installedExeInheritsContainingPCAndCanOverrideIt() {
        val exe = GameDrive(3).root(files).resolve("Game/foo.EXE")
        assertEquals(3, GameDrive.read(files, exe).slot)
        GameDrive(0).save(files, exe)
        assertEquals(0, GameDrive.read(files, exe).slot)
        GameDrive(4).save(files, exe)
        assertEquals(4, GameDrive.read(files, exe).slot)
        GameDrive(3).save(files, exe)
        assertEquals(3, GameDrive.read(files, exe).slot)
        for (outside in listOf("pc-3/cache/file.exe", "pc-3/c2/file.exe", "pc-9/c/file.exe", "c/file.exe"))
            assertEquals(0, GameDrive.read(files, files.resolve(outside)).slot)
    }

    @Test fun rejectLinkedDrive() {
        val other = home.newFolder()
        try {
            Files.createSymbolicLink(files.resolve("pc-2").toPath(), other.toPath())
        } catch (e: IOException) {
            org.junit.Assume.assumeNoException(e)
        }
        assertThrows(SecurityException::class.java) { GameDrive(2).root(files) }
        assertFalse(other.resolve("c").exists())
    }
}
