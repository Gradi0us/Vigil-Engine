package com.vigil.engine.ui.kit

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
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
        APPS(0xffbd72e5.toInt(), 0xff8131bc.toInt()),
        FILES(0xff58acff.toInt(), 0xff0968e6.toInt()),
        LIBRARY(0xfff671a6.toInt(), 0xffcc2869.toInt()),
        SETTINGS(0xffa8adb6.toInt(), 0xff555b66.toInt()),
        TRASH(0xffa9aeb9.toInt(), 0xff616774.toInt()),
        WINDOWS(0xff50bdad.toInt(), 0xff087d70.toInt())
    }

    private fun tile(size: Int, top: Int, base: Int, dark: Boolean, draw: Canvas.(Paint) -> Unit): Bitmap {
        val bitmap = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bitmap)
        canvas.scale(size / 100f, size / 100f)
        val shape = Path().apply {
            moveTo(50f, 1f)
            lineTo(64f, 1f)
            cubicTo(90f, 1f, 99f, 10f, 99f, 36f)
            lineTo(99f, 64f)
            cubicTo(99f, 90f, 90f, 99f, 64f, 99f)
            lineTo(36f, 99f)
            cubicTo(10f, 99f, 1f, 90f, 1f, 64f)
            lineTo(1f, 36f)
            cubicTo(1f, 10f, 10f, 1f, 36f, 1f)
            close()
        }
        val p = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
        p.shader = LinearGradient(50f, 1f, 50f, 99f, top, base, Shader.TileMode.CLAMP)
        canvas.drawPath(shape, p)
        p.shader = null
        if (dark) {
            p.color = 0x20031229
            canvas.drawPath(shape, p)
        }
        canvas.save()
        canvas.clipPath(shape)
        p.color = Color.WHITE
        draw.invoke(canvas, p)
        canvas.restore()
        p.reset()
        p.isAntiAlias = true
        p.style = Paint.Style.STROKE
        p.strokeWidth = 1.4f
        p.color = Color.WHITE
        p.shader = LinearGradient(50f, 0f, 50f, 100f, 0x78ffffff, 0x28ffffff, Shader.TileMode.CLAMP)
        canvas.drawPath(shape, p)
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
        val colors = GameArt.colors(title)
        return tile(size, colors.sky, colors.base, dark) { p ->
            p.color = Color.WHITE
            p.textAlign = Paint.Align.CENTER
            p.typeface = face
            p.textSize = 51f
            val text = title.trim().ifEmpty { "?" }
            val initial = text.substring(0, Character.charCount(text.codePointAt(0))).uppercase()
            p.textSize *= minOf(1f, 66f / p.measureText(initial))
            drawText(initial, 50f, 50f - (p.ascent() + p.descent()) / 2, p)
        }
    }

    fun plate(icon: Bitmap, size: Int, dark: Boolean = false): Bitmap {
        val src = if (icon.config == Bitmap.Config.HARDWARE) icon.copy(Bitmap.Config.ARGB_8888, false) else icon
        val colors = GameArt.colors(src)
        return tile(size, colors.sky, colors.base, dark) { p ->
            val span = if (GameArt.isBadge(src.width, src.height) && !GameArt.isPicture(src))
                GameArt.span(src.width, src.height, size, .74f) * 100f / size
            else 100f * maxOf(src.width, src.height) / minOf(src.width, src.height)
            GameArt.center(this, src, span, p)
        }
    }
}
