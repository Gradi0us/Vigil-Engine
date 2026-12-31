package com.vigil.engine

import java.io.File
import java.nio.file.Files
import java.nio.file.LinkOption
import java.nio.file.StandardCopyOption

/** The PC edition supplies its own Windows guest. Only use the private demo directory. */
internal object DemoGame {
    const val NAME = "Beacon Bay"
    const val ASSET = "demo/$NAME.exe"

    fun extract(files: File, bytes: ByteArray): Program {
        require(bytes.size >= 64 && bytes[0] == 77.toByte() && bytes[1] == 90.toByte())
        val root = files.canonicalFile
        val dir = root.resolve("vigil-demo")
        check(dir.canonicalFile == dir && (dir.mkdir() || dir.isDirectory))
        val file = dir.resolve("$NAME.exe")
        if (Files.isRegularFile(file.toPath(), LinkOption.NOFOLLOW_LINKS) &&
            file.length() == bytes.size.toLong() && file.readBytes().contentEquals(bytes))
            return Program(NAME, file)
        val tmp = File.createTempFile("demo", ".part", dir)
        try {
            tmp.writeBytes(bytes)
            Files.move(tmp.toPath(), file.toPath(), StandardCopyOption.ATOMIC_MOVE,
                StandardCopyOption.REPLACE_EXISTING)
        } finally {
            tmp.delete()
        }
        return Program(NAME, file)
    }
}
