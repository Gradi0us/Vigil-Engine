package com.vigil.engine

internal object ProfileEnv {
    fun apply(env: MutableMap<String, String>, mask: Int) {
        require(mask in 0..31)
        val switches = mapOf("he.driver" to 1, "he.dichvu" to 2, "ban.chung" to 8)
        val opts = env["VIGIL_OPT"].orEmpty().split(';').filter {
            it.isNotBlank() && it.substringBefore('=').trim() !in switches
        }
        env["VIGIL_OPT"] = (opts + switches.map { (name, bit) ->
            "$name=" + (if (mask and bit != 0) "1" else "0")
        }).joinToString(";")
        for ((key, bit) in listOf("VIGIL_HID_REPORTS" to 4, "VIGIL_SHARED_EVENTS" to 16)) {
            if (mask and bit != 0) env[key] = "1" else env.remove(key)
        }
    }
}
