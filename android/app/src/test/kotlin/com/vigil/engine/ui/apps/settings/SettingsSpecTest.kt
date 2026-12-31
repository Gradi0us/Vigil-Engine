package com.vigil.engine.ui.apps.settings

import com.vigil.engine.*
import com.vigil.engine.ui.theme.Accent
import org.junit.Assert.*
import org.junit.Test
import java.io.File

class SettingsSpecTest {
    private val spec = SettingsSpec.standard
    private fun row(id: String) = spec.byId.getValue(id)
    private fun values(id: String) = row(id).options.map { it.value }

    @Test fun referenceCoversExactlyThePersistedKeysAndDefaults() {
        val ref = generateSequence(File("").absoluteFile) { it.parentFile }
            .map { it.resolve("docs/ui/REF-v1-settings-keys.md") }.first { it.isFile }
        val cells = ref.readLines().filter { it.startsWith("| `") }.map { it.split('|') }
        val keys = cells.map { it[1].trim().trim('`') }
        assertEquals(keys.size, keys.toSet().size)
        assertEquals(spec.keys, keys.toSet() + "ui.icon.scale")
        for ((key, fields) in keys.zip(cells)) {
            for (setting in spec.rows.filter { it.key == key || it.gameKey == key }) {
                val value = if (setting.gameKey == key) "inherit" else setting.default
                assertEquals(key, fields[3].trim(), when (value) {
                    null -> "∅"
                    "" -> "\"\""
                    else -> value.toString()
                })
            }
        }
    }

    @Test fun uniqueIdsValidNavigationAndChoices() {
        assertEquals(spec.rows.size, spec.byId.size)
        assertEquals(Section.entries.toSet(), spec.rows.map { it.section }.toSet())
        for (s in spec.rows) {
            assertTrue(s.id, s.title.vi.isNotBlank() && s.title.en.isNotBlank())
            s.parent?.let {
                assertEquals(Kind.PAGE, row(it).kind)
                assertEquals(s.section, row(it).section)
            }
            if (s.kind == Kind.SLIDER) assertTrue(s.percent(s.default) in s.range)
            if (s.options.isNotEmpty()) {
                assertTrue(s.id, s.default in values(s.id))
                assertEquals(s.options.size, values(s.id).distinct().size)
            }
        }
    }

    @Test fun desktopIconScaleUsesFloatAndFivePercentSteps() {
        val icon = row("ui.icon.scale")
        assertEquals(Section.DESK, icon.section)
        assertEquals("ui.icon.scale", icon.key)
        assertEquals(1f, icon.default)
        assertEquals(75..150, icon.range)
        assertEquals(5, icon.percentStep)
        assertEquals(15, icon.divisions)
        assertEquals(100, icon.sliderPercent(icon.sliderPosition(icon.percent(icon.default))))
        assertEquals(100, icon.percent(null))
        assertEquals(100, icon.percent(Float.NaN))
        assertEquals(75, icon.percent(0f))
        assertEquals(150, icon.percent(2f))
        assertEquals(105, icon.percent(1.04f))
        for (percent in 75..150 step 5) {
            assertEquals(percent, icon.sliderPercent(icon.sliderPosition(percent)))
            assertEquals(percent / 100f, icon.sliderValue(percent))
            assertEquals(percent, icon.percent(icon.sliderValue(percent)))
        }
        assertTrue(icon.id in SettingsChanges.keys)
        for (other in spec.rows.filter { it.kind == Kind.SLIDER && it != icon }) {
            assertEquals(1, other.percentStep)
            assertEquals(other.default, other.sliderValue(other.percent(other.default)))
        }
    }

    @Test fun statusFollowsMainEffectsAndIgnoresInactiveModifiers() {
        val saved = mutableMapOf<String, Any>("opt.hinh.tile" to 67, "opt.hinh.flow" to true)
        assertFalse(engineEnabled(saved::get))
        for ((key, value) in mapOf("opt.hinh.optics" to 1, "opt.hinh.net" to 3,
            "opt.hinh.fluid" to 2, "opt.gpu.astc" to 1)) {
            saved[key] = value
            assertTrue(engineEnabled(saved::get))
            saved[key] = 0
            assertFalse(engineEnabled(saved::get))
        }
    }

    @Test fun engineMovesWithoutChangingKeysValuesOrGameOverrides() {
        val optics = row("opt.hinh.optics")
        assertEquals(listOf(0, 3, 4, 5, 2, 1), optics.availableOptions(1).map { it.value })
        assertEquals(optics.options, optics.availableOptions(0))
        assertEquals(13, Section.entries.size)
        assertEquals(Section.IMAGE.ordinal + 1, Section.ENGINE.ordinal)
        val engine = spec.visible(Visibility()).filter { it.section == Section.ENGINE }
        assertEquals(listOf("opt.hinh.optics", "opt.hinh.tile", "opt.hinh.net", "opt.hinh.fluid",
            "opt.hinh.flow", "opt.gpu.astc"), engine.map { it.key })
        assertEquals(listOf(0, 100, 0, 0, false, 0), engine.map { it.default })
        assertEquals(listOf(50, 55, 67, 75, 85, 100), values("opt.hinh.tile"))
        for (item in engine) {
            assertEquals(item.id, item.key)
            assertFalse(Visibility(game = true).allows(item))
            assertTrue(item.note.vi.isNotBlank() && item.note.en.isNotBlank())
            assertTrue(item in spec.search("Vigil Game Engine", Visibility()))
        }
        assertEquals(listOf("screen", "frame"), spec.visible(Visibility()).filter {
            it.section == Section.IMAGE }.map { it.key })
        assertEquals("screen-<id>", row("screen").keyFor(true))
    }

    @Test fun matchesExistingStorageDomains() {
        assertEquals(Store.SIZES, values("screen"))
        assertEquals(Store.ratios, values("opt.hinh.tile"))
        assertEquals(HardwareOptions.cpuModes, values("hw.cpu"))
        assertEquals(HardwareOptions.gpuModes, values("hw.gpu"))
        assertEquals(TempStorage.modes, values(TempStorage.KEY))
        assertEquals(Accent.entries.map { it.key }, values("ui.accent"))
        assertEquals(SettingsChanges.keys, spec.keys.filter { it.startsWith("ui.") || it.startsWith("dock.") }.toSet())
        assertEquals(70..130, row("dock.size").range)
        assertEquals(listOf("system", "vi", "en"), values("language"))
        assertEquals(listOf("auto", false, true), values("man.<path>"))
        assertEquals(listOf("auto", "full", "standard", "custom"), values("mode"))
        assertEquals(listOf(0, 3, 4, 5, 2), values("opt.hinh.optics"))
        assertEquals(listOf(0, 2), values("opt.hinh.fluid"))
        assertEquals(listOf("auto", "0", "1"), values("opt.cpu.cache"))
        for (key in listOf("frame", "metric", "ban.co", "pad")) assertEquals(key, (0..2).toList(), values(key))
        for (key in listOf("opt.gpu.astc", "opt.hinh.net")) assertEquals(key, (0..3).toList(), values(key))
        assertEquals(listOf(0, 4096, 5120, 6144, 8192), values(Store.RAM))
        assertEquals(listOf(0, -1, 2048, 4096, 8192, 12288), values(Store.PAGE))
        assertEquals(listOf(16, 32, 64, 120), values(Store.GUARD))
        assertEquals(listOf(0, 100, 250, 500, -1), values(Store.MBPS))
        assertEquals(listOf(0, 256, 512, 1024), values(Store.CACHE))
    }

    @Test fun existingNativeDefaults() {
        val defaults = mapOf("1280x720" to "screen", "system" to "language", "blue" to "ui.accent",
            "desktop" to "ui.start", "genie" to "ui.minimize", 62 to "ui.glass", 100 to "dock.size",
            55 to "dock.zoom", 2 to "ban.co", 32 to Store.GUARD)
        for ((expected, key) in defaults) assertEquals(key, expected, row(key).default)
        for (key in listOf("hw.avx", "day", "hint", "opt.nhip.deu")) assertEquals(key, true, row(key).default)
        for (key in listOf("drag", "covers.online", "fps", "cao", "opt.mem.ngansach",
            "opt.nhip.dem", "opt.cpu.ghikhung", "opt.hinh.flow", "dock.hide", "ui.calm"))
            assertEquals(key, false, row(key).default)
        for (key in (Store.memoryKeys - Store.GUARD) + listOf("metric", "frame", "pad", "opt.gpu.astc"))
            assertEquals(key, 0, row(key).default)
    }

    @Test fun masksRoundTripWithoutChangingAdjacentBits() {
        for ((id, bit) in HardwareOptions.isaBits) {
            assertEquals(bit, row(id).bit)
            assertEquals(bit, row(id).maskAfter(0, false))
        }
        for (i in 0..4) assertEquals(1 shl i, row("driver.$i").maskAfter(0, true))
        for (s in spec.rows.filter { it.bit > 0 }) for (before in 0..31) {
            for (on in listOf(false, true)) {
                val after = s.maskAfter(before, on)
                assertEquals(on, s.bitEnabled(after))
                assertEquals(before, s.maskAfter(after, s.bitEnabled(before)))
            }
        }
    }

    @Test fun searchIsBilingualAccentInsensitiveAndFollowsVisibility() {
        fun find(q: String, state: Visibility = Visibility()) = spec.search(q, state).map { it.id }
        assertEquals(find("ĐỘ PHÂN GIẢI"), find("  do   phan giai "))
        assertTrue("screen" in find("do phan giai"))
        assertTrue("ui.glass" in find("đo đục"))
        assertTrue("ui.calm" in find("reduce motion"))
        assertTrue("FMA3" !in find("fma3"))
        assertTrue("FMA3" in find("fma3", Visibility(cpu = "custom")))
        assertTrue("FMA3" !in find("fma3", Visibility(cpu = "custom", avx = false)))
        assertTrue(Store.GUARD !in find("gioi han ghi", Visibility(paging = false)))
        assertTrue("diagnostics-enabled" !in find("firebase"))
        assertTrue("diagnostics-enabled" in find("firebase", Visibility(diagnostics = true)))
        assertTrue(find("home.pin").isEmpty())
    }

    @Test fun generalSettingsRemainDiscoverableWithoutReportDelivery() {
        for (configured in listOf(false, true)) {
            val state = Visibility(diagnostics = configured)
            val general = spec.visible(state).filter { it.section == Section.GENERAL }
            assertEquals(listOf("language", "covers.online", "diagnostics-enabled"), general.map { it.id })
            assertEquals(2, general.groupBy { it.group }.size)
            assertEquals(general.last(), spec.search("chia se chan doan", state).single())
            assertEquals(general.last(), spec.search("share diagnostics", state).single())
            assertEquals(configured, general.last().note.en.contains("Firebase"))
            assertTrue(spec.search("share diagnostics", state.copy(game = true)).isEmpty())
        }
    }

    @Test fun gameScopeOnlyOffersActualOverrides() {
        val game = Visibility(game = true, exe = true, driver = "custom")
        val keys = spec.rows.filter(game::allows).mapNotNull { it.keyFor(true) }.toSet()
        assertEquals(setOf("mode", "mask", "screen-<id>", "man.<path>", "drive-<id>"), keys)
        assertFalse(game.copy(shared = false).allows(row("man.<path>")))
        assertFalse(game.copy(exe = false).allows(row("drive-<id>")))
        assertFalse(game.copy(driver = "inherit").allows(row("driver.1")))
    }

    @get:org.junit.Rule
    val temp = org.junit.rules.TemporaryFolder()

    @Test fun gameResolutionUsesExistingFilesAndRemovesOverrides() {
        val root = temp.root
        val exe = File(root, "game.exe")
        val profile = GameResolution(root, exe)
        assertNull(profile.read())
        for (size in values("screen")) {
            profile.save(size as String)
            assertEquals(size, GameResolution(root, exe).read())
            val file = root.listFiles()!!.single()
            assertTrue(file.name.startsWith("screen-"))
            assertEquals(size, file.readText())
        }
        profile.save(null)
        assertNull(profile.read())
        assertTrue(root.listFiles()!!.isEmpty())
    }

    @Test fun driveResetFollowsTheLocationOfTheExecutable() {
        val root = temp.root
        for (home in GameDrive.SLOTS) {
            val exe = File(GameDrive(home).path(root), "game.exe")
            assertEquals(home, GameDrive.read(root, exe).slot)
            for (slot in GameDrive.SLOTS) {
                GameDrive(slot).save(root, exe)
                assertEquals(slot, GameDrive.read(root, exe).slot)
            }
            GameDrive.containing(root, exe).save(root, exe)
            assertEquals(home, GameDrive.read(root, exe).slot)
            assertFalse(root.listFiles()!!.any { it.name.startsWith("drive-") })
        }
    }

    @Test fun limitsRespectAvailableSpaceAndKeepCustomRam() {
        val stats = MemoryStats(6000, 2200, 8192, null)
        assertEquals(listOf(0, -1, 2048), stats.choices(row(Store.PAGE), 4096).map { it.value })
        assertEquals(listOf(0, 4096, 5120, 4500, "custom"), stats.choices(row(Store.RAM), 4500).map { it.value })
    }
}
