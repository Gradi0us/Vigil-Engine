package com.vigil.engine

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import java.io.File
import java.io.IOException
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Đọc vài thứ từ EXE mà không chạy nó: biểu tượng lớn nhất, và nó có dùng GPU không. Tệp hỏng thì trả về null, không ném lỗi. */
class PeInfo private constructor(private val f: RandomAccessFile) {
    private class Sect(val va: Long, val size: Long, val raw: Long, val rawSize: Long)
    private val sects = ArrayList<Sect>()
    private var imports = 0L; private var res = 0L

    private fun bytes(at: Long, n: Int): ByteBuffer {
        if (n < 0 || n > 8 shl 20 || at < 0 || at + n > f.length()) throw IOException(Look.t("ngoài tệp", "Read past end of file"))
        val b = ByteArray(n); f.seek(at); f.readFully(b)
        return ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN)
    }
    private fun off(rva: Long): Long {
        for (s in sects) if (rva >= s.va && rva < s.va + maxOf(s.size, s.rawSize) && rva - s.va < s.rawSize) return s.raw + rva - s.va
        throw IOException(Look.t("RVA sai", "Invalid RVA"))
    }
    private fun open() {
        if (bytes(0, 2).short.toInt() != 0x5a4d) throw IOException(Look.t("không phải EXE", "Not an EXE file"))
        val pe = bytes(0x3c, 4).int.toLong(); val h = bytes(pe, 24)
        if (h.getInt(0) != 0x4550) throw IOException(Look.t("không phải PE", "Not a PE file"))
        val count = h.getShort(6).toInt() and 0xffff; val optSize = h.getShort(20).toInt() and 0xffff
        val o = bytes(pe + 24, optSize); val dirs = if (o.getShort(0).toInt() == 0x20b) 112 else 96
        if (optSize >= dirs + 24) { imports = o.getInt(dirs + 8).toLong() and 0xffffffffL; res = o.getInt(dirs + 16).toLong() and 0xffffffffL }
        if (count > 96) throw IOException(Look.t("quá nhiều phần", "Too many sections"))
        val t = bytes(pe + 24 + optSize, count * 40)
        for (i in 0 until count) { fun u(k: Int): Long { return t.getInt(i * 40 + k).toLong() and 0xffffffffL }; sects.add(Sect(u(12), u(8), u(20), u(16))) }
    }
    private fun gpu(): Boolean {
        if (imports == 0L) return false
        var at = off(imports)
        for (i in 0 until 512) {
            val d = bytes(at, 20); at += 20
            val name = d.getInt(12).toLong() and 0xffffffffL
            if (name == 0L) return false
            val s = StringBuilder(); val p = off(name); val b = bytes(p, minOf(64L, f.length() - p).toInt())
            while (b.hasRemaining()) { val c = b.get().toInt(); if (c == 0) break; s.append(c.toChar()) }
            val n = s.toString().lowercase()
            if (n.startsWith("d3d") && !n.startsWith("d3dcompiler") || n == "dxgi.dll" || n == "vulkan-1.dll" || n == "opengl32.dll" || n == "ddraw.dll" || n == "unityplayer.dll") return true
        }
        return false
    }
    /** Các mục của một thư mục tài nguyên: mã (hoặc -1 nếu là tên) và vị trí. */
    private fun entries(at: Long): List<Pair<Int, Long>> {
        val h = bytes(at, 16); val n = (h.getShort(12).toInt() and 0xffff) + (h.getShort(14).toInt() and 0xffff)
        if (n > 4096) throw IOException(Look.t("tài nguyên hỏng", "Damaged resource"))
        val b = bytes(at + 16, n * 8)
        return (0 until n).map { val id = b.getInt(it * 8); Pair(if (id < 0) -1 else id, b.getInt(it * 8 + 4).toLong() and 0xffffffffL) }
    }
    private fun leaf(base: Long, e: Long): ByteBuffer {
        var v = e; var deep = 0
        while (v and 0x80000000L != 0L) { if (++deep > 3) throw IOException(Look.t("tài nguyên lồng quá sâu", "Resources nested too deeply")); v = entries(base + (v and 0x7fffffffL)).first().second }
        val d = bytes(base + v, 8)
        return bytes(off(d.getInt(0).toLong() and 0xffffffffL), d.getInt(4))
    }
    private fun icon(want: Int): Bitmap? {
        if (res == 0L) return null
        val base = off(res); val top = entries(base)
        val groups = top.firstOrNull { it.first == 14 } ?: return null; val icons = top.firstOrNull { it.first == 3 } ?: return null
        val g = leaf(base, entries(base + (groups.second and 0x7fffffffL)).first().second)
        val n = g.getShort(4).toInt() and 0xffff
        class One(val size: Int, val bits: Int, val id: Int)
        val all = (0 until n).filter { 6 + it * 14 + 14 <= g.capacity() }.map { val k = 6 + it * 14; One((g.get(k).toInt() and 0xff).let { w -> if (w == 0) 256 else w }, g.getShort(k + 6).toInt(), g.getShort(k + 12).toInt() and 0xffff) }
        val pick = all.filter { it.size >= want }.minWithOrNull(compareBy({ it.size }, { -it.bits })) ?: all.maxWithOrNull(compareBy({ it.size }, { it.bits })) ?: return null
        val e = entries(base + (icons.second and 0x7fffffffL)).firstOrNull { it.first == pick.id } ?: return null
        val d = leaf(base, e.second)
        if (d.capacity() > 8 && d.getInt(0) == 0x474e5089) return Covers.decode(android.graphics.ImageDecoder.createSource(ByteBuffer.wrap(d.array())), want)
        return dib(d)
    }
    private fun dib(d: ByteBuffer): Bitmap? {
        val head = d.getInt(0); val w = d.getInt(4); val h = d.getInt(8) / 2; val bpp = d.getShort(14).toInt(); val used = d.getInt(32)
        if (w !in 1..512 || h !in 1..512 || bpp !in intArrayOf(1, 4, 8, 24, 32)) return null
        val colors = if (bpp <= 8) (if (used in 1..256) used else 1 shl bpp) else 0
        val px = head + colors * 4; val row = (w * bpp + 31) / 32 * 4; val mask = px + row * h; val mrow = (w + 31) / 32 * 4
        val o = IntArray(w * h); var seen = false
        for (y in 0 until h) for (x in 0 until w) {
            val r = px + (h - 1 - y) * row
            val c = when (bpp) {
                32 -> d.getInt(r + x * 4)
                24 -> (d.get(r + x * 3).toInt() and 0xff) or ((d.get(r + x * 3 + 1).toInt() and 0xff) shl 8) or ((d.get(r + x * 3 + 2).toInt() and 0xff) shl 16)
                else -> { val i = (d.get(r + x * bpp / 8).toInt() and 0xff) shr (8 - bpp - x * bpp % 8) and ((1 shl bpp) - 1); if (i < colors) d.getInt(head + i * 4) and 0xffffff else 0 }
            }
            if (bpp == 32 && c ushr 24 != 0) seen = true
            o[y * w + x] = c
        }
        if (!seen) for (y in 0 until h) for (x in 0 until w) { // không có alpha: dùng mặt nạ
            val k = mask + (h - 1 - y) * mrow + x / 8
            val hide = k < d.capacity() && (d.get(k).toInt() shr (7 - x % 8)) and 1 != 0
            o[y * w + x] = if (hide) 0 else o[y * w + x] or (0xff shl 24)
        }
        return Bitmap.createBitmap(o, w, h, Bitmap.Config.ARGB_8888)
    }
    companion object {
        private fun <T> with(exe: File, act: PeInfo.() -> T): T? = try { RandomAccessFile(exe, "r").use { f -> PeInfo(f).run { open(); act() } } } catch (_: IOException) { null } catch (_: RuntimeException) { null }
        fun icon(exe: File, want: Int): Bitmap? = with(exe) { icon(want) }
        /** Nạp thẳng Direct3D, Vulkan hay OpenGL: nên chạy toàn màn hình để GPU vẽ thẳng, khỏi chép khung. */
        fun usesGpu(exe: File): Boolean = with(exe) { gpu() } ?: false
    }
}
