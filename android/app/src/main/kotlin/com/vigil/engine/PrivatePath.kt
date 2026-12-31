package com.vigil.engine

import java.io.File
import java.nio.file.Files

// Android có thể đặt bí danh cho filesDir. Không đi theo liên kết con, kể cả liên kết đứt.
internal object PrivatePath {
    fun resolve(root: File, relative: String): File {
        var dir = root.canonicalFile
        for (part in relative.split('/')) {
            if (part.isEmpty() || part == "." || part == ".." || '\\' in part) throw SecurityException()
            dir = File(dir, part)
            if (Files.isSymbolicLink(dir.toPath())) throw SecurityException()
        }
        if (!dir.canonicalFile.toPath().startsWith(root.canonicalFile.toPath())) throw SecurityException()
        return dir
    }
}
