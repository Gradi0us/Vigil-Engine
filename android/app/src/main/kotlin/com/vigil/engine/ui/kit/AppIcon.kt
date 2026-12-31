package com.vigil.engine.ui.kit

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Rect
import android.graphics.Shader
import android.graphics.Typeface
import android.util.LruCache
import com.vigil.engine.DesktopActivity
import com.vigil.engine.Engine
import java.io.File
import java.nio.file.Files

internal fun trashHasItems(folder: File): Boolean {
    val path = folder.toPath()
    return try {
        Files.isDirectory(path, java.nio.file.LinkOption.NOFOLLOW_LINKS) &&
            Files.newDirectoryStream(path).use { it.iterator().hasNext() }
    } catch (_: java.io.IOException) {
        false
    } catch (_: java.nio.file.DirectoryIteratorException) {
        false
    } catch (_: SecurityException) {
        false
    }
}

/** Dựng sẵn tới cỡ phóng tiêu chuẩn của Dock. */
object AppIcon {
    enum class Kind(val light: Int, val deep: Int) {
        APPS(0xfffffef8.toInt(), 0xffe4e9f1.toInt()),
        FILES(0xff55d9ff.toInt(), 0xff0065f9.toInt()),
        LIBRARY(0xffff9346.toInt(), 0xffab1cf5.toInt()),
        SETTINGS(0xffe3e7ee.toInt(), 0xff8a95a5.toInt()),
        TRASH(0xffa9aeb9.toInt(), 0xff616774.toInt()),
        WINDOWS(0xff35e4cc.toInt(), 0xff0099ac.toInt())
    }

    private fun tile(size: Int, top: Int, base: Int, dark: Boolean,
                     content: IconCanvas.(Paint) -> Unit): Bitmap {
        val bitmap = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bitmap)
        canvas.scale(size / 100f, size / 100f)
        val art = IconCanvas(canvas)
        art.tile(top, base, dark) { shape ->
            canvas.save()
            canvas.clipPath(shape)
            art.content(Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG))
            canvas.restore()
        }
        return bitmap
    }

    private data class Key(val kind: Kind, val size: Int, val dark: Boolean, val full: Boolean)
    private val cache = object : LruCache<Key, Bitmap>(4 * 1024 * 1024) {
        override fun sizeOf(key: Key, value: Bitmap) = value.allocationByteCount
    }

    // Dock hiện chỉ truyền loại, kích thước và giao diện. Chỉ xem mục đầu tiên khi dựng lại ô.
    private fun trashFull(): Boolean {
        val desktop = Engine.listener as? DesktopActivity ?: return false
        return trashHasItems(File(desktop.filesDir, "desktop-trash"))
    }

    fun own(kind: Kind, size: Int, dark: Boolean = false): Bitmap =
        own(kind, size, dark, kind == Kind.TRASH && trashFull())

    fun own(kind: Kind, size: Int, dark: Boolean, full: Boolean): Bitmap {
        val pixels = (size * 1.55f + .5f).toInt()
        val key = Key(kind, pixels, dark, full && kind == Kind.TRASH)
        return cache.get(key) ?: Bitmap.createBitmap(pixels, pixels, Bitmap.Config.ARGB_8888).also {
            val canvas = Canvas(it)
            canvas.scale(pixels / 100f, pixels / 100f)
            IconCanvas(canvas).draw(kind, dark, key.full)
            cache.put(key, it)
        }
    }

    private class IconCanvas(val canvas: Canvas) : AppArt<Path>() {
        private val brush = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            strokeJoin = Paint.Join.ROUND
            strokeCap = Paint.Cap.ROUND
        }

        override fun path(build: Pen.() -> Unit) = Path().also {
            build(object : Pen {
                override fun move(x: Float, y: Float) = it.moveTo(x, y)
                override fun line(x: Float, y: Float) = it.lineTo(x, y)
                override fun curve(a: Float, b: Float, c: Float, d: Float, x: Float, y: Float) =
                    it.cubicTo(a, b, c, d, x, y)
                override fun close() = it.close()
            })
        }
        override fun rect(x: Int, y: Int, w: Int, h: Int, r: Int) = Path().apply {
            addRoundRect(x.toFloat(), y.toFloat(), (x+w).toFloat(), (y+h).toFloat(),
                r.toFloat(), r.toFloat(), Path.Direction.CW)
        }
        override fun oval(x: Int, y: Int, rx: Int, ry: Int) = Path().apply {
            addOval((x-rx).toFloat(), (y-ry).toFloat(), (x+rx).toFloat(), (y+ry).toFloat(), Path.Direction.CW)
        }
        override fun paint(shape: Path, colors: IntArray, x: Int, y: Int, endX: Int, endY: Int,
                           stroke: Float, dy: Float) {
            brush.style = if (stroke == 0f) Paint.Style.FILL else Paint.Style.STROKE
            brush.strokeWidth = stroke
            brush.color = if (colors.size == 1) colors[0] else Color.WHITE
            brush.shader = if (colors.size == 1) null else LinearGradient(x.toFloat(), y.toFloat(),
                endX.toFloat(), endY.toFloat(), colors, null, Shader.TileMode.CLAMP)
            canvas.save()
            canvas.translate(0f, dy)
            canvas.drawPath(shape, brush)
            canvas.restore()
        }
    }

    internal fun letter(title: String, size: Int, dark: Boolean, face: Typeface): Bitmap {
        val colors = GameArt.iconColors(title)
        return tile(size, colors.sky, colors.base, dark) { p ->
            waves()
            p.color = Color.WHITE
            p.textAlign = Paint.Align.CENTER
            p.typeface = face
            p.textSize = 48f
            val initial = GameArt.initial(title)
            p.textSize *= minOf(1f, 64f / p.measureText(initial))
            val bounds = Rect()
            p.getTextBounds(initial, 0, initial.length, bounds)
            p.setShadowLayer(3f, 0f, 2f, 0x55132356)
            canvas.drawText(initial, 50f, 50f - bounds.exactCenterY(), p)
        }
    }

    fun plate(icon: Bitmap, size: Int, dark: Boolean = false): Bitmap {
        val src = if (icon.config == Bitmap.Config.HARDWARE) icon.copy(Bitmap.Config.ARGB_8888, false) else icon
        return tile(size, Kind.APPS.light, Kind.APPS.deep, dark) { p ->
            val span = GameArt.iconSpan(src.width, src.height, GameArt.isPicture(src))
            GameArt.center(canvas, src, span, p)
        }
    }
}
