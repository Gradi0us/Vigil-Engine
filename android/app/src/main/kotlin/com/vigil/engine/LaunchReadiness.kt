package com.vigil.engine

import java.io.File
import java.io.IOException
import java.io.RandomAccessFile

// A mounted volume, stat() and a cached import scan can all outlive actual
// read access. Sample the file as the app UID without mapping a large EXE.
internal object LaunchReadiness {
    enum class Failure { UNAVAILABLE, TRUNCATED, BAD_HEADER, CHANGED }

    fun check(file: File): Failure? {
        if (!file.isFile) return Failure.UNAVAILABLE
        return try {
            RandomAccessFile(file, "r").use { input ->
                val size = input.length()
                val exe = file.extension.equals("exe", true)
                if (size < if (exe) 64L else 1L) return Failure.TRUNCATED
                if (exe && input.readUnsignedShort() != 0x4d5a) return Failure.BAD_HEADER
                input.seek(size - 1)
                input.readUnsignedByte()
                if (input.length() != size || file.length() != size) Failure.CHANGED else null
            }
        } catch (_: IOException) {
            Failure.UNAVAILABLE
        } catch (_: SecurityException) {
            Failure.UNAVAILABLE
        }
    }
}
