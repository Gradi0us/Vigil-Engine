package com.vigil.engine

import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.nio.file.LinkOption
import java.security.MessageDigest

/** Slot 0 keeps the original drive. Several EXEs from the same installation can share a slot. */
internal class GameDrive(val slot: Int) {
    init { require(slot in SLOTS) }

    companion object {
        val SLOTS = 0..4
        private fun choice(files: File, exe: File): File {
            val key = MessageDigest.getInstance("SHA-256").digest(exe.absolutePath.toByteArray())
                .joinToString("") { (it.toInt() and 255).toString(16).padStart(2, '0') }
            return PrivatePath.resolve(files, "drive-$key")
        }

        // With no explicit override, an EXE installed in a private C drive uses that PC.
        fun containing(files: File, exe: File): GameDrive {
            val path = exe.canonicalFile.toPath()
            val base = files.canonicalFile.toPath()
            if (path.startsWith(base)) {
                for (slot in SLOTS) {
                    if (slot != 0 && path.startsWith(base.resolve("pc-$slot").resolve("c"))) {
                        return GameDrive(slot)
                    }
                }
            }
            return GameDrive(0)
        }

        fun read(files: File, exe: File): GameDrive {
            if (!exe.extension.equals("exe", true)) return GameDrive(0)
            val file = choice(files, exe)
            if (Files.notExists(file.toPath(), LinkOption.NOFOLLOW_LINKS)) return containing(files, exe)
            // A damaged setting must never redirect a game's writes into another drive.
            if (file.isFile && file.length() == 1L) {
                val slot = file.readText().toIntOrNull()
                if (slot != null && slot in SLOTS) return GameDrive(slot)
            }
            throw IOException("Invalid Vigil drive setting")
        }
    }

    fun save(files: File, exe: File) {
        require(exe.extension.equals("exe", true))
        val dest = choice(files, exe)
        if (slot == containing(files, exe).slot) Files.deleteIfExists(dest.toPath()) else dest.atomicWrite(slot.toString())
    }

    fun title() = if (slot == 0) Look.t("PC chung", "Shared PC") else Look.t("PC riêng $slot", "Private PC $slot")
    private fun scoped(path: String) = if (slot == 0) path else "pc-$slot/$path"
    fun path(files: File): File = PrivatePath.resolve(files, scoped("c"))
    fun ledger(files: File): File = PrivatePath.resolve(files, scoped("moi-truong-da-cai.json"))
    fun userFolder(files: File, name: String): File =
        PrivatePath.resolve(files, scoped("c/Users/vigil/$name"))

    private fun ensure(dir: File): File {
        if (!dir.isDirectory && !dir.mkdirs() && !dir.isDirectory) throw IOException("Cannot create "+dir.name)
        return dir
    }

    fun root(files: File): File = ensure(path(files))
    fun tmp(cache: File): File = ensure(PrivatePath.resolve(cache, scoped("tmp")))

    fun prepare(files: File, cache: File, env: MutableMap<String, String>) {
        if (slot == 0) return
        val c = root(files)
        val temp = tmp(cache)
        env["VIGIL_ROOT"] = c.path
        env["HOME"] = temp.path
        env["TMPDIR"] = temp.path
        // The engine derives IPC from the C drive. Keep the guest's own TEMP inside it.
        env.remove("VIGIL_RUN")
        env.remove("VG_TEMP_DIR")
        // The host matches VGENV_ literally, but Windows ignores case in the guest name.
        env.keys.removeAll { key ->
            key.startsWith("VGENV_") &&
                (key.equals("VGENV_TEMP", ignoreCase = true) || key.equals("VGENV_TMP", ignoreCase = true))
        }
    }
}
