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

    private fun lift(p: P, depth: Float = 3f) {
        flat(p, 0x16071538, depth * 1.6f, depth * 1.4f)
        flat(p, 0x30071538, depth * .7f, depth)
        flat(p, 0x54071538, 0f, depth * .7f)
    }

    private fun rim(p: P, y: Int, end: Int, width: Float = 1.5f) =
        shade(p, y, end, 0xfaffffff, 0x55ffffff, 0x18ffffff, 0x91ffffff, tilt = 5, stroke = width)

    fun draw(kind: AppIcon.Kind, dark: Boolean, full: Boolean) {
        val tile = path {
            move(36f, 1f)
            line(64f, 1f)
            curve(90f, 1f, 99f, 10f, 99f, 36f)
            line(99f, 64f)
            curve(99f, 90f, 90f, 99f, 64f, 99f)
            line(36f, 99f)
            curve(10f, 99f, 1f, 90f, 1f, 64f)
            line(1f, 36f)
            curve(1f, 10f, 10f, 1f, 36f, 1f)
            close()
        }
        shade(tile, 2, 96, kind.light.toLong(), kind.deep.toLong(), tilt = 12)
        if (dark) flat(tile, 0x3706102b)
        shade(tile, 0, 95, 0x62ffffff, 0x00ffffff, 0x000d0b36, 0x320d0b36, tilt = 10)
        rim(tile, 0, 106, 1.35f)
        when (kind) {
            AppIcon.Kind.APPS -> apps()
            AppIcon.Kind.FILES -> files()
            AppIcon.Kind.LIBRARY -> pad()
            AppIcon.Kind.SETTINGS -> gear()
            AppIcon.Kind.WINDOWS -> widgets()
            AppIcon.Kind.TRASH -> bin(full)
        }
    }

    private fun apps() {
        fun jewel(x: Int, y: Int, a: Long, b: Long, c: Long) {
            val block = rect(x, y, 28, 28, 9)
            lift(block)
            shade(block, y, y + 28, a, b, c)
            rim(block, y, y + 28)
            flat(rect(x + 6, y + 3, 15, 2, 1), 0x72ffffff)
        }
        jewel(18, 18, 0xfffff4b9, 0xffffb33c, 0xffff762c)
        jewel(54, 18, 0xffc4f9ff, 0xff43dcff, 0xff3287fa)
        jewel(18, 54, 0xffc2ffdd, 0xff45e8b6, 0xff00b995)
        jewel(54, 54, 0xffffd9e4, 0xffff7899, 0xfff23570)
    }

    private fun files() {
        val back = path {
            move(16f, 69f)
            line(16f, 28f)
            curve(16f, 23f, 19f, 20f, 24f, 20f)
            line(38f, 20f)
            curve(45f, 20f, 46f, 29f, 53f, 29f)
            line(76f, 29f)
            curve(81f, 29f, 84f, 32f, 84f, 37f)
            line(84f, 69f)
            close()
        }
        lift(back)
        shade(back, 20, 60, 0xffe1faff, 0xff51bdff, 0xff0870db)
        rim(back, 20, 56)
        flat(rect(23, 34, 54, 30, 4), 0xffb5d9ff)
        flat(rect(20, 39, 60, 33, 4), 0xfff9ffff)
        val front = path {
            move(13f, 51f)
            curve(12f, 46f, 15f, 44f, 20f, 44f)
            line(80f, 44f)
            curve(85f, 44f, 88f, 46f, 87f, 51f)
            line(83f, 72f)
            curve(82f, 77f, 80f, 79f, 74f, 79f)
            line(26f, 79f)
            curve(20f, 79f, 18f, 77f, 17f, 72f)
            close()
        }
        lift(front)
        shade(front, 44, 79, 0xffe6ffff, 0xff8be3ff, 0xff4eb6ff, 0xff77d2ff, tilt = 3)
        rim(front, 44, 79, 2f)
        flat(rect(24, 51, 19, 4, 2), 0x6b007bc4)
        flat(rect(24, 52, 19, 3, 1), 0xccffffff)
    }

    private fun pad() {
        for (x in listOf(23, 56)) flat(rect(x, 23, 21, 14, 6), 0xff353455)
        val body = path {
            move(35f, 27f)
            curve(45f, 27f, 55f, 27f, 65f, 27f)
            curve(82f, 26f, 85f, 45f, 88f, 65f)
            curve(90f, 80f, 78f, 83f, 69f, 73f)
            line(60f, 63f)
            line(40f, 63f)
            line(31f, 73f)
            curve(22f, 83f, 10f, 80f, 12f, 65f)
            curve(15f, 45f, 18f, 26f, 35f, 27f)
            close()
        }
        lift(body)
        shade(body, 27, 78, 0xffffffff, 0xfff3f2ff, 0xffb9bada, 0xff8e8fb8)
        rim(body, 27, 78)
        flat(rect(45, 32, 10, 3, 1), 0xfffa507f)
        flat(rect(21, 41, 20, 7, 2), 0xff302d4a)
        flat(rect(28, 35, 7, 19, 2), 0xff302d4a)
        for (x in listOf(42, 58)) {
            flat(dot(x, 56, 7), 0xff17172e)
            shade(dot(x, 55, 5), 50, 60, 0xff777a9b, 0xff33334d)
        }
        fun key(x: Int, y: Int, color: Long) {
            flat(dot(x, y + 1, 4), 0xff555171)
            flat(dot(x, y, 4), color)
            flat(dot(x - 1, y - 2, 1), 0xbaffffff)
        }
        key(69, 36, 0xffffae12)
        key(77, 44, 0xffff3860)
        key(61, 44, 0xff1286ff)
        key(69, 52, 0xff14bd90)
    }

    private fun gear() {
        val socket = dot(50, 50, 41)
        shade(socket, 9, 91, 0xff21283a, 0xff556377, 0xffa9b5c7)
        rim(socket, 85, 10)
        val wheel = path {
            for (i in 0 until 12) {
                fun point(deg: Int, radius: Float) {
                    val a = Math.toRadians((i * 30 + deg).toDouble())
                    val x = 50 + radius * cos(a).toFloat()
                    val y = 49 + radius * sin(a).toFloat()
                    if (i == 0 && deg == -10) move(x, y) else line(x, y)
                }
                point(-10, 29f)
                point(-6, 37f)
                point(6, 37f)
                point(10, 29f)
            }
            close()
        }
        lift(wheel)
        flat(wheel, 0xff414d62, 1.5f, 2f)
        shade(wheel, 14, 84, 0xffffffff, 0xffe8edf5, 0xffa6b4c8, 0xfffafcff, tilt = 11)
        rim(wheel, 15, 82)
        val well = dot(50, 49, 22)
        shade(well, 27, 71, 0xff313949, 0xff657893, 0xffd2daea)
        rim(well, 70, 26)
        val hub = dot(50, 49, 15)
        lift(hub, 2f)
        shade(hub, 35, 63, 0xffffffff, 0xffb1c0d6, 0xfff3f6fd, tilt = 5)
        rim(hub, 35, 64)
        shade(dot(50, 49, 8), 41, 57, 0xff101c31, 0xff495976)
    }

    private fun widgets() {
        val chart = rect(17, 17, 66, 40, 9)
        lift(chart)
        shade(chart, 17, 57, 0xff314473, 0xff142146)
        rim(chart, 17, 57)
        for ((i, h) in listOf(9, 18, 13, 24, 20, 27).withIndex()) {
            shade(rect(24 + 9*i, 50 - h, 6, h, 2), 24, 50, 0xffbbfff6, 0xff24d9b3)
        }
        val calendar = rect(17, 63, 66, 19, 6)
        lift(calendar, 2f)
        shade(calendar, 63, 82, 0xffffffff, 0xffbee8f6)
        flat(rect(24, 70, 23, 5, 2), 0xff2598a3)
        val clock = dot(68, 64, 20)
        lift(clock)
        shade(clock, 44, 84, 0xffffffff, 0xffd6e9ff)
        flat(clock, 0xff304467, 3f)
        flat(path { move(68f, 52f); line(68f, 64f); line(77f, 68f) }, 0xff233553, 4f)
        flat(dot(68, 64, 3), 0xffff7344)
    }

    private fun bin(full: Boolean) {
        val body = path {
            move(21f, 29f)
            line(79f, 29f)
            line(73f, 78f)
            curve(72f, 88f, 28f, 88f, 27f, 78f)
            close()
        }
        lift(body)
        shade(body, 28, 86, 0xff425372, 0xff728eb1, 0xffb4d6ea)
        shade(oval(50, 29, 29, 9), 20, 38, 0xff23324d, 0xff637b9a)
        if (full) {
            flat(path {
                move(30f, 50f); line(19f, 21f); line(44f, 12f); line(62f, 45f); close()
            }, 0xffffb85a)
            flat(path {
                move(39f, 47f); line(49f, 9f); line(75f, 16f); line(67f, 50f); close()
            }, 0xffffffff)
            flat(path { move(52f, 18f); line(67f, 22f); move(50f, 24f); line(62f, 27f) },
                0xff74a5e9, 3f)
            flat(path { move(26f, 34f); line(57f, 23f); line(67f, 56f); line(35f, 68f); close() },
                0xffe9f5ff)
            flat(path { move(38f, 56f); line(75f, 30f); line(68f, 74f); line(50f, 79f); close() },
                0xfffdf5db)
        }
        val glass = path {
            move(21f, 29f)
            curve(21f, 40f, 79f, 40f, 79f, 29f)
            line(73f, 78f)
            curve(72f, 88f, 28f, 88f, 27f, 78f)
            close()
        }
        shade(glass, 33, 84, 0x9feaffff, 0x508fc6ff, 0xafecfdff)
        rim(glass, 27, 83, 2f)
        flat(path { move(30f, 41f); line(34f, 74f) }, 0xafffffff, 4f)
        flat(path { move(71f, 42f); line(67f, 74f) }, 0x85ffffff, 2f)
        if (!full) flat(oval(50, 29, 29, 9), 0xc0f0fbff, 2.5f)
        flat(path { move(21f, 29f); curve(21f, 40f, 79f, 40f, 79f, 29f) }, 0xfff4fcff, 4f)
    }
}
