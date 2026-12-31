package com.vigil.engine.ui.apps

import com.vigil.engine.Program
import com.vigil.engine.Programs

/** Chỉ tách tên tự sinh. Không đổi tên tự đặt, đường dẫn, hay truy vấn tải bìa. */
internal val Program.displayTitle: String
    get() {
        val stem = exe.nameWithoutExtension
        if (name == stem && '_' !in stem && '.' !in stem) return splitTitle(name)
        val generated = Programs.tidy(stem)
        return if (name == generated || name == stem) splitTitle(generated) else name
    }

private val wordBreak = Regex("""(?<=[\p{Lu}\p{Ll}\d])(?=\p{Lu}\p{Ll})""")
private val number = Regex("""(\p{L}{2,})(\d+)(?=$|\s|\p{Lu}\p{Ll})""")

internal fun splitTitle(name: String): String =
    wordBreak.replace(number.replace(name, "$1 $2"), " ")

internal fun Program.matchesTitle(query: String): Boolean =
    name.contains(query, true) || displayTitle.contains(query, true)
