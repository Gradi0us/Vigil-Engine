package com.vigil.engine.ui.kit

import kotlin.math.cos
import kotlin.math.sin

/** Cùng đường vẽ cho Canvas trên máy và bản kiểm tra Java2D. Đơn vị 1/100 cạnh. */
internal abstract class AppArt<P> {
    interface Pen {
        fun move(x: Float, y: Float)
        fun line(x: Float, y: Float)
        fun curve(a: Float, b: Float, c: Float, d: Float, x: Float, y: Float)
        fun close()
    }

    protected abstract fun path(build: Pen.() -> Unit): P
    protected abstract fun rect(x: Int, y: Int, w: Int, h: Int, r: Int): P
    protected abstract fun oval(x: Int, y: Int, rx: Int, ry: Int): P
    protected abstract fun paint(shape: P, colors: IntArray, x: Int, y: Int, endX: Int, endY: Int,
                                 stroke: Float, dy: Float)

    private fun flat(p: P, color: Long, stroke: Float = 0f, dy: Float = 0f) =
        paint(p, intArrayOf(color.toInt()), 0, 0, 0, 0, stroke, dy)

    private fun shade(p: P, y: Int, end: Int, vararg stops: Long, tilt: Int = 0, stroke: Float = 0f) =
        paint(p, IntArray(stops.size) { stops[it].toInt() }, 50 - tilt, y, 50 + tilt, end, stroke, 0f)

    private fun dot(x: Int, y: Int, r: Int) = oval(x, y, r, r)

    // Tán bóng bằng những nét đồng tâm, kể cả trên Canvas phần mềm.
    private fun lift(p: P, depth: Float = 2f) {
        flat(p, 0x0c061946, depth * 2f, depth)
        flat(p, 0x18061946, depth, depth)
        flat(p, 0x40061946, dy = depth * .85f)
    }

    private fun rim(p: P, y: Int, end: Int, width: Float = 1.25f) =
        shade(p, y, end, 0xeeffffff, 0x38ffffff, 0x00ffffff, 0x55ffffff, stroke = width)

    // Góc cong liên tục, tiếp tuyến chuyển dần từ cạnh thẳng sang đường chéo.
    fun tile(top: Int, base: Int, dark: Boolean, content: (P) -> Unit) {
        val tile = path {
            move(34f, 1f)
            line(66f, 1f)
            curve(79f, 1f, 87.5f, 1.5f, 93f, 7f)
            curve(98.5f, 12.5f, 99f, 21f, 99f, 34f)
            line(99f, 66f)
            curve(99f, 79f, 98.5f, 87.5f, 93f, 93f)
            curve(87.5f, 98.5f, 79f, 99f, 66f, 99f)
            line(34f, 99f)
            curve(21f, 99f, 12.5f, 98.5f, 7f, 93f)
            curve(1.5f, 87.5f, 1f, 79f, 1f, 66f)
            line(1f, 34f)
            curve(1f, 21f, 1.5f, 12.5f, 7f, 7f)
            curve(12.5f, 1.5f, 21f, 1f, 34f, 1f)
            close()
        }
        val fill = tileColors(top, base, dark)
        paint(tile, fill, 50, 1, 50, 99, 0f, 0f)
        content(tile)
        shade(tile, 1, 99, 0x95ffffff, 0x00ffffff, 0x00ffffff, 0x00ffffff, 0x23ffffff, stroke = .9f)
    }

    private fun tileColors(top: Int, base: Int, dark: Boolean): IntArray {
        fun tone(rgb: Int): Int {
            if (!dark) return rgb
            fun channel(shift: Int) = (((rgb ushr shift and 255) * 95 + 50) / 100) shl shift
            return (255 shl 24) or channel(16) or channel(8) or channel(0)
        }
        return intArrayOf(tone(top), tone(base))
    }

    fun draw(kind: AppIcon.Kind, dark: Boolean, full: Boolean) {
        if (kind == AppIcon.Kind.TRASH) return bin(full, dark)
        tile(kind.light, kind.deep, dark) {
            when (kind) {
                AppIcon.Kind.APPS -> apps()
                AppIcon.Kind.FILES -> files()
                AppIcon.Kind.LIBRARY -> pad(dark)
                AppIcon.Kind.SETTINGS -> gear()
                AppIcon.Kind.WINDOWS -> windows()
                AppIcon.Kind.TRASH -> Unit
            }
        }
    }

    fun waves() {
        shade(path {
            move(0f, 32f)
            curve(38f, 34f, 62f, 97f, 100f, 60f)
            line(100f, 100f)
            line(0f, 100f)
            close()
        }, 30, 95, 0x40ffffff, 0x00ffffff)
        shade(path {
            move(0f, 78f)
            curve(53f, 91f, 64f, 37f, 100f, 34f)
            line(100f, 100f)
            line(0f, 100f)
            close()
        }, 32, 99, 0x40ffffff, 0x00183375)
    }

    private fun apps() {
        fun cell(x: Int, y: Int, top: Long, bottom: Long) {
            val block = rect(x, y, 20, 20, 6)
            lift(block, 1.2f)
            shade(block, y, y + 20, top, bottom)
            rim(block, y, y + 20, .8f)
        }
        cell(14, 14, 0xffffb43c, 0xffff6915)
        cell(40, 14, 0xffffe95a, 0xffffb800)
        cell(66, 14, 0xff8af064, 0xff12bf58)
        cell(14, 40, 0xff64adff, 0xff1261ff)
        cell(40, 40, 0xffb989ff, 0xff7735f6)
        cell(66, 40, 0xffff88ce, 0xffff2887)
        cell(14, 66, 0xffff7366, 0xffff2339)
        cell(40, 66, 0xff48ead1, 0xff00afa8)
        cell(66, 66, 0xff65e4ff, 0xff009bfa)
    }

    private fun files() {
        val back = path {
            move(13f, 66f)
            line(13f, 28f)
            curve(13f, 21f, 16f, 18f, 23f, 18f)
            line(36f, 18f)
            curve(43f, 18f, 45f, 28f, 52f, 28f)
            line(77f, 28f)
            curve(84f, 28f, 87f, 31f, 87f, 38f)
            line(87f, 66f)
            close()
        }
        lift(back)
        shade(back, 18, 43, 0xfffcffff, 0xffa8dfff, 0xff3786e8)
        rim(back, 18, 44)
        val front = path {
            move(12f, 46f)
            curve(12f, 40f, 15f, 37f, 21f, 37f)
            line(40f, 37f)
            curve(46f, 37f, 47f, 33f, 53f, 33f)
            line(79f, 33f)
            curve(85f, 33f, 88f, 36f, 88f, 42f)
            line(86f, 71f)
            curve(85.5f, 78f, 82f, 81f, 75f, 81f)
            line(25f, 81f)
            curve(18f, 81f, 14.5f, 78f, 14f, 71f)
            close()
        }
        lift(front, 2.6f)
        shade(front, 33, 81, 0xffffffff, 0xffeafaff, 0xffa2dbff)
        rim(front, 33, 81, 1.5f)
    }

    private fun pad(dark: Boolean) {
        val body = path {
            move(34f, 24f)
            line(66f, 24f)
            curve(81f, 24f, 84f, 39f, 88.5f, 62f)
            curve(92f, 79f, 79f, 84f, 69f, 73f)
            line(61f, 64f)
            curve(59f, 62f, 58f, 62f, 56f, 62f)
            line(44f, 62f)
            curve(42f, 62f, 41f, 62f, 39f, 64f)
            line(31f, 73f)
            curve(21f, 84f, 8f, 79f, 11.5f, 62f)
            curve(16f, 39f, 19f, 24f, 34f, 24f)
            close()
        }
        lift(body, 2.5f)
        shade(body, 24, 78, 0xffffffff, 0xfffffbff, 0xffe9deff)
        rim(body, 24, 78)
        val kind = AppIcon.Kind.LIBRARY
        val fill = tileColors(kind.light, kind.deep, dark)
        fun cut(p: P) = paint(p, fill, 50, 1, 50, 99, 0f, 0f)
        cut(rect(21, 41, 23, 7, 2))
        cut(rect(29, 33, 7, 23, 2))
        cut(dot(68, 36, 4))
        cut(dot(60, 44, 4))
        cut(dot(76, 44, 4))
        cut(dot(68, 52, 4))
    }

    private fun gear() {
        val socket = dot(50, 50, 43)
        lift(socket, 1.5f)
        shade(socket, 7, 93, 0xff222733, 0xff404753, 0xff626d7c)
        rim(socket, 93, 7)
        val wheel = path {
            val pitch = 2 * Math.PI / 28
            for (i in 0 until 28) {
                fun point(offset: Double, radius: Float, start: Boolean = false) {
                    val angle = (i + offset) * pitch
                    val x = 50 + radius * cos(angle).toFloat()
                    val y = 50 + radius * sin(angle).toFloat()
                    if (start) move(x, y) else line(x, y)
                }
                point(-.32, 36f, start = i == 0)
                point(-.21, 41.5f)
                point(.21, 41.5f)
                point(.32, 36f)
            }
            close()
        }
        fun steel(p: P) {
            flat(p, 0xff151b27, 1.5f, 1.4f)
            shade(p, 12, 88, 0xffffffff, 0xffdbe2ed, 0xffa4aebd, 0xffedf2f9, tilt = 9)
            rim(p, 11, 89, .85f)
        }
        steel(wheel)
        val well = dot(50, 50, 29)
        shade(well, 21, 79, 0xff161d2c, 0xff414a5b, 0xff687383)
        rim(well, 79, 21)
        val spokes = path {
            for (i in 0 until 5) {
                val a = i * 2 * Math.PI / 5
                val dx = sin(a).toFloat()
                val dy = -cos(a).toFloat()
                // Đo dọc và ngang theo trục của từng nan.
                fun edge(radius: Float, side: Float) =
                    line(50 + radius * dx - side * dy, 50 + radius * dy + side * dx)
                if (i == 0) move(46f, 40f) else edge(10f, -4f)
                edge(31f, -3.5f)
                edge(31f, 3.5f)
                edge(10f, 4f)
            }
            close()
        }
        steel(spokes)
        shade(dot(50, 50, 31), 19, 81, 0xfff8fbff, 0xff9daabb, 0xffe7edf8, stroke = 4f)
        flat(dot(50, 50, 34), 0x9068788b, 1f)
        steel(dot(50, 50, 14))
        shade(dot(50, 50, 8), 42, 58, 0xff111824, 0xff4e5868)
        rim(dot(50, 50, 8), 58, 42)
    }

    private fun windows() {
        fun pane(x: Int, y: Int, base: Long) {
            val panel = rect(x, y, 56, 44, 7)
            lift(panel, 2f)
            flat(panel, 0x39006680, 2f)
            shade(panel, y, y + 44, 0xffffffff, base)
            rim(panel, y, y + 44)
        }
        pane(32, 16, 0xff71d4da)
        pane(22, 28, 0xffa0e7ea)
        pane(12, 40, 0xffe1fbff)
        flat(path { move(13f, 56f); line(67f, 56f) }, 0x3523798e, 1f)
        flat(dot(20, 48, 3), 0xffff5348)
        flat(dot(29, 48, 3), 0xffffb714)
        flat(dot(38, 48, 3), 0xff24c85c)
    }

    private fun bin(full: Boolean, dark: Boolean) {
        val mouth = oval(50, 16, 36, 11)
        val body = path {
            move(14f, 16f)
            curve(14f, 30.5f, 86f, 30.5f, 86f, 16f)
            line(77f, 87f)
            curve(76f, 99f, 24f, 99f, 23f, 87f)
            close()
        }
        flat(body, 0x59102440, 3.4f, 1f)
        flat(mouth, 0x45102440, 4f)
        shade(mouth, 5, 27, 0x9b172f4a, 0x606b94ad)
        flat(mouth, if (dark) 0xeaffffff else 0xd9ffffff, 2.5f)
        if (full) {
            val paper = path {
                move(27f, 62f)
                line(19f, 19f)
                line(33f, 7f)
                line(45f, 10f)
                line(58f, 1f)
                line(74f, 7f)
                line(81f, 19f)
                line(73f, 48f)
                line(69f, 81f)
                line(34f, 85f)
                close()
            }
            flat(paper, 0x46142740, 1.8f)
            shade(paper, 2, 82, 0xffffffff, 0xffe1ebf6, 0xffafbfd9)
            flat(path {
                move(19f, 19f)
                line(41f, 24f)
                line(33f, 7f)
                line(53f, 17f)
                line(58f, 1f)
                line(65f, 22f)
                line(81f, 19f)
                line(59f, 46f)
                line(47f, 33f)
                line(27f, 62f)
                close()
            }, 0xffbbcbe2)
            flat(path {
                move(24f, 42f)
                line(45f, 49f)
                line(58f, 32f)
                line(75f, 41f)
                line(71f, 71f)
                line(57f, 76f)
                line(47f, 67f)
                line(30f, 75f)
                close()
            }, 0xfff9fcff)
            flat(path {
                move(30f, 75f)
                line(45f, 49f)
                line(57f, 76f)
                line(60f, 58f)
                line(75f, 41f)
                line(71f, 71f)
                line(57f, 76f)
                line(47f, 67f)
                close()
            }, 0xffb0c3df)
        }
        shade(body, 16, 96, 0xa0f2fcff, 0x588fbde4, 0x6097caf6, 0xdff7ffff)
        paint(body, intArrayOf(0x7093c5df, 0x66ffffff, 0x00ffffff, 0x201e577d, 0x80ffffff.toInt()),
            14, 50, 86, 50, 0f, 0f)
        shade(oval(50, 87, 26, 7), 80, 94, 0x1d134f78, 0x57c2def1, 0xafffffff)
        flat(body, 0xcfffffff, 1.6f)
        for (i in -3..3) {
            val stripe = path {
                move(50f + 9 * i, 34f - i * i * .5f)
                line(50f + 7 * i, 86f - i * i * .5f)
            }
            flat(stripe, if (i == -3 || i == 3) 0xcbffffff else 0x38ffffff, 2.6f)
        }
        flat(path {
            move(14f, 16f)
            curve(14f, 30.5f, 86f, 30.5f, 86f, 16f)
        }, 0xfff7fcff, 3.4f)
    }
}
