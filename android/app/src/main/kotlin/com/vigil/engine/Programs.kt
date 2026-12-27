package com.vigil.engine

import android.content.Context
import java.io.File
import java.io.IOException
import java.util.Locale

/** Một chương trình hiện trên màn hình nền. */
class Program(val name: String, val exe: File, val args: List<String> = emptyList(), val cover: File? = null, val library: Boolean = false, val folder: File = exe.parentFile ?: exe, val query: String = "")

/** Gom chương trình từ thư viện của app chứa engine, lối tắt Windows đã cài, và các thư mục game. */
object Programs {
    fun shelf(c: Context) = File(c.filesDir, "ban-game.tsv") // app chứa engine ghi: tên, EXE, ảnh bìa, tham số
    internal val dull = Regex("(unins|uninst|setup|install|crash|report|redist|vcredist|dxsetup|dxwebsetup|helper|updater|update|prereq|touchup|cleanup|dotnet|directx|oalinst|physx|launchermod|quicksfv|easyanticheat|start_protected_game).*", RegexOption.IGNORE_CASE)

    fun find(c: Context): List<Program> {
        val out = LinkedHashMap<String, Program>()
        val hidden = Library.read(c, out)
        fun add(p: Program) { if (out.size < 2000 && p.exe.path.lowercase() !in hidden && p.exe.isFile) out.putIfAbsent(p.exe.path.lowercase(Locale.ROOT), p) }
        try {
            shelf(c).takeIf { it.isFile }?.forEachLine { row ->
                val f = row.split('\t')
                if (f.size >= 2 && f[1].isNotBlank()) add(Program(f[0], File(f[1]), f.getOrNull(3)?.split('\u0001')?.filter { it.isNotEmpty() } ?: emptyList(), f.getOrNull(2)?.takeIf { it.isNotBlank() }?.let { File(it) }?.takeIf { it.isFile }, true))
            }
        } catch (_: IOException) { }
        val root = Store.root(c)
        for (d in listOf("ProgramData/Microsoft/Windows/Start Menu", "users", "Users")) walk(File(root, d), 9) { if (it.name.endsWith(".lnk", true)) target(root, it)?.let { t -> if (!dull.matches(it.name)) add(Program(it.name.dropLast(4), t)) } }
        for (d in listOf(Store.games(c), Store.outside(c)) + Store.folders(c)) for (top in d.listFiles()?.sortedBy { it.name.lowercase() } ?: emptyList()) {
            val all = if (top.isDirectory) Files.findExe(top, 3) else if (top.extension.lowercase() in setOf("exe", "jar")) listOf(top) else emptyList()
            val good = all.filter { !dull.matches(it.name) }
            if (top.isDirectory && good.size > 3) good.maxByOrNull { it.length() }?.let { add(Program(tidy(top.name), it)) } // một game: EXE lớn nhất là game, phần còn lại tìm được trong Tệp
            else good.forEach { add(Program(tidy(it.nameWithoutExtension), it)) }
        }
        return out.values.toList()
    }
    fun tidy(s: String) = s.replace('_', ' ').replace('.', ' ').replace(Regex("\\s+"), " ").trim().replaceFirstChar { it.titlecase(Locale.ROOT) }.ifEmpty { s }

    private fun walk(d: File, deep: Int, act: (File) -> Unit) { for (f in d.listFiles() ?: return) if (f.isDirectory) { if (deep > 0) walk(f, deep - 1, act) } else act(f) }

    /** Đích của tệp .lnk: LinkInfo, đường dẫn trên ổ của máy. */
    private fun target(root: File, lnk: File): File? {
        try {
            if (lnk.length() !in 0x4c..65536) return null
            val b = java.nio.ByteBuffer.wrap(lnk.readBytes()).order(java.nio.ByteOrder.LITTLE_ENDIAN)
            if (b.getInt(0) != 0x4c) return null
            val flags = b.getInt(0x14); var at = 0x4c
            if (flags and 1 != 0) at += 2 + (b.getShort(at).toInt() and 0xffff)
            if (flags and 2 == 0) return null
            val head = b.getInt(at + 4); val s = StringBuilder()
            if (head >= 0x24) { var k = at + b.getInt(at + 0x1c); while (b.getShort(k).toInt() != 0) { s.append(b.getShort(k).toInt().toChar()); k += 2 } }
            else { var k = at + b.getInt(at + 0x10); while (b.get(k).toInt() != 0) { s.append((b.get(k).toInt() and 0xff).toChar()); k++ } }
            return host(root, s.toString())?.takeIf { it.name.endsWith(".exe", true) }
        } catch (_: RuntimeException) { return null } catch (_: IOException) { return null }
    }
    /** C:\a\B.exe -> tệp thật, không phân biệt hoa thường. */
    internal fun host(root: File, win: String): File? {
        if (win.length < 4 || !win.startsWith("C:\\", true)) return null
        var f = root
        for (p in win.substring(3).split('\\')) { if (p.isEmpty() || p == "." || p == "..") return null; f = File(f, p).takeIf { it.exists() } ?: f.listFiles()?.firstOrNull { it.name.equals(p, true) } ?: return null }
        return f
    }
}
