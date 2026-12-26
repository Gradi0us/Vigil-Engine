package com.vigil.engine

import java.io.File
import java.net.URI
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

fun main() {
    val base = URI("https://example.org/release")
    fun accept(url: String) = checkedUrl(base.resolve(url), listOf("example.org"))
    check(accept("/next").host == "example.org")
    for (url in listOf("http://example.org/", "//example.org.evil/", "https://name@example.org", "//example.org:404"))
        check(runCatching { accept(url) }.isFailure)
    val dir = Files.createTempDirectory("runtime-tests").toFile()
    try {
        val zip = File(dir, "test.zip")
        fun archive(vararg names: Pair<String, Int>) {
            ZipOutputStream(zip.outputStream()).use { z ->
                for ((name, level) in names) {
                    z.putNextEntry(ZipEntry(name))
                    z.write(ByteBuffer.allocate(8).putInt(0xcafebabe.toInt()).putInt(level).array())
                    z.closeEntry()
                }
            }
        }
        val tmp = File(dir, "extract").apply { mkdir() }
        for (path in listOf("../escape", "ok\\..\\..\\escape", "/absolute", "C:\\escape")) {
            archive(path to 0)
            check(runCatching { unpack(zip, tmp) }.isFailure)
            check(!File(dir, "escape").exists())
        }
        for ((major, level) in listOf(52 to 8, 53 to 17, 61 to 17, 62 to 21, 65 to 21, 66 to 22)) {
            archive("A.class" to major, "B.class" to 51)
            check(javaLevel(zip) == level)
        }
        unpack(zip, tmp)
        check(File(tmp, "A.class").length() == 8L)
        for (wide in listOf(true, false)) {
            val pe = ByteBuffer.allocate(1536).order(ByteOrder.LITTLE_ENDIAN)
            fun word(at: Int, v: Int) { pe.putShort(at, v.toShort()) }
            fun num(at: Int, v: Int) { pe.putInt(at, v) }
            word(0, 0x5a4d); num(60, 128); num(128, 0x4550)
            word(132, if (wide) 0x8664 else 0x14c); word(134, 1)
            val opt = 152
            word(opt, if (wide) 0x20b else 0x10b)
            val dirs = opt + if (wide) 112 else 96
            val section = dirs + 128
            word(148, section - opt)
            num(section + 12, 4096); num(section + 16, 1024); num(section + 20, 512)
            num(dirs - 4, 16); num(dirs + 8, 4096); num(dirs + 104, 4196); num(dirs + 112, 4296)
            num(524, 4396); num(612, 1); num(616, 4496)
            pe.position(812); pe.put("One.DLL".toByteArray())
            pe.position(912); pe.put("Two.dll".toByteArray())
            val file = File(dir, "example.exe").apply { writeBytes(pe.array()) }
            check(binaryInfo(file) == BinaryInfo(if (wide) "x64" else "x86", true, setOf("one.dll", "two.dll")))
            file.writeBytes(byteArrayOf(0))
            check(binaryInfo(file) == null)
        }
        val book = File(dir, "ledger.json")
        book.atomicWrite("{broken")
        check(recover(book, { "{}" }) { require(it == "{}"); it } == "{}")
        check(book.readText() == "{}")
        check(dir.listFiles()!!.single { ".bad-" in it.name }.readText() == "{broken")
        println("OK: redirects, ZIP, class versions, PE32/PE32+ imports, delay imports, CLR, recovery")
    } finally { dir.deleteRecursively() }
}
