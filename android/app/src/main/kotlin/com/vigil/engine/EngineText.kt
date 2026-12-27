package com.vigil.engine

internal object EngineText {
    // Mã công tắc cũng là khóa cấu hình, giữ nguyên khi hiển thị.
    private val descriptions = mapOf(
        "gpu.vet" to "Log GPU passes if the device is lost",
        "nhip.man" to "Schedule frames using Vulkan display timing",
        "wow.buffer" to "Copy only changed D3D10/11 buffer regions on x86 Unmap",
        "he.dichvu" to "Start Windows services marked for automatic startup",
        "cpu.tusua" to "Track self-modifying code",
        "cpu.cache" to "Save translated code to disk for future runs",
        "cpu.rao" to "Skip memory barriers for private data",
        "cpu.ve" to "Predict function return addresses",
        "cpu.gop" to "Combine x86 instructions into one ARM instruction",
        "cpu.chep" to "Use ARM64 loops to copy, clear and compare memory",
        "mem.heap" to "Give each thread its own heap cache",
        "mem.tranglon" to "Request large pages for translated code and large heaps",
        "mem.thang" to "Let the GPU read CPU writes directly on shared memory",
        "mem.nguoi" to "Swap out rarely used data first",
        "mem.tra" to "Return unused memory to the system immediately",
        "mem.motban" to "Keep a single copy of textures and graphics buffers",
        "mem.tep" to "Map large files to reduce swap use",
        "mem.apluc" to "Clear low-cost caches first when memory runs low",
        "mem.rong" to "Release empty Vulkan blocks when memory runs low",
        "mem.doigpu" to "Wait for submitted GPU work to free memory near the limit",
        "mem.bolenh" to "Release idle command pools when memory runs low",
        "mem.conlai" to "Limit the DXGI budget to available RAM",
        "mem.ramthat" to "Report available RAM without a minimum",
        "mem.ngansach" to "Base shared VRAM on physical RAM",
        "mem.maygame" to "Report RAM left after system and GPU use",
        "mem.shaderxong" to "Release shader modules after building pipelines",
        "mem.odia" to "Move inactive data from compressed RAM to disk",
        "mem.khe" to "Free memory between frames",
        "mem.lenh" to "Release old D3D12 command buffers once the GPU finishes",
        "mem.lenhdu" to "Return surplus command buffers to the driver",
        "mem.huy" to "Wait only for queues with pending work before freeing GPU memory",
        "mem.tepgpu" to "Read files directly into GPU-accessible memory",
        "cpu.cua" to "Avoid draining writes on API return",
        "cpu.cuahinh" to "Use lighter barriers when recording D3D12 draws",
        "cpu.l3" to "Use LRCPC3 vector memory operations",
        "cpu.nha" to "Use release stores instead of separate barriers",
        "cpu.boghi" to "Skip unused register writes",
        "cpu.gopsse" to "Combine SSE copies and logic operations",
        "cpu.trabam" to "Mix high bits into branch target lookups",
        "cpu.tratrang" to "Check page permissions through virtual memory",
        "cpu.bamtrang" to "Share the code page hash",
        "cpu.phuchoi" to "Restore groups of direct branches",
        "cpu.dodich" to "Measure translation time on the main thread",
        "nhip.botgoi" to "Skip unnecessary wake-ups",
        "cpu.ghikhung" to "Log slow frames",
        "cpu.dichphu" to "Build missing code blocks on a worker thread",
        "cpu.khoanhe" to "Check locks before atomic updates",
        "cpu.khoa" to "Speed up critical section entry and exit",
        "cpu.goc" to "Translate system instructions directly",
        "cpu.vecto" to "Optimize sequences of vector copies",
        "cpu.x87" to "Translate x87 operations directly",
        "cpu.tach" to "Group common branch paths together",
        "cpu.anhxa" to "Run cached code directly from mapped files",
        "gpu.astc" to "Compress textures with ASTC when needed",
        "io.thumuc" to "Cache directory listings",
        "io.doctruoc" to "Read ahead during sequential file access",
        "gpu.gop" to "Merge render passes with the same target",
        "gpu.nap" to "Skip unnecessary attachment loads and stores",
        "gpu.tile" to "Reduce tile loads, stores and pass breaks",
        "gpu.rao" to "Limit barriers to the required GPU stages",
        "gpu.nen" to "Keep textures compressed",
        "gpu.chung" to "Use a shared shader while compiling",
        "gpu.dungnen" to "Build pipelines on a background thread",
        "gpu.cache" to "Cache shaders and pipelines on disk",
        "gpu.som" to "Submit work as soon as the GPU is free",
        "gpu.luong" to "Record draw commands on a separate thread",
        "gpu.tra" to "Speed up GPU address and descriptor lookups",
        "gpu.nho" to "Cache recent descriptor lookups per thread",
        "gpu.shader" to "Simplify translated shaders",
        "gpu.hoi" to "Count occlusion samples during rendering",
        "gpu.indirect" to "Read ExecuteIndirect counters",
        "gpu.trung" to "Skip duplicate state and descriptor updates",
        "ban.chung" to "Share one desktop across processes",
        "nhip.tieng" to "Increase XAudio2 buffering after underruns",
        "nhip.deu" to "Space frames evenly",
        "nhip.dem" to "Buffer one extra frame",
        "nhip.cuoi" to "Prioritize work at the end of each frame",
        "nhip.ngungan" to "Limit how long waiting threads sleep",
        "nhip.ngu" to "Put spinning threads to sleep",
        "nhip.dosuc" to "Measure CPU cluster performance",
        "nhip.vai" to "Assign threads by role and core speed",
        "nhip.nhan" to "Run heavy frame tasks on fast cores",
        "nhip.nop" to "Combine small command submissions",
        "nhip.tai" to "Batch work while loading",
        "so.thieu" to "Log missing functions and interfaces",
        "nhip.tuchon" to "Try scheduling optimizations automatically",
        "cpu.danhdau" to "Relax memory ordering for marked accesses",
        "he.driver" to "Load software-only Windows drivers",
        "gpu.vung" to "Limit attachment loads and stores to the active area",
        "gpu.noi" to "Join render passes across command lists",
        "gpu.xoa" to "Clear UAVs with a repeating bit pattern",
        "mem.capdan" to "Allocate default buffer heaps gradually",
        "gpu.bctep" to "Move original D3D12 BC textures to disk",
        "mem.tran" to "Limit physical RAM use",
        "mem.ramao" to "Set private virtual memory size",
        "mem.demao" to "Cache virtual memory pages",
        "mem.hanmuc" to "Report the disk write limit",
        "mem.ghithua" to "Delay virtual RAM writes for short-lived data",
        "mem.ghilai" to "Avoid rewriting nearly unchanged pages",
        "mem.onong" to "Shrink the cache in stages and retain reused pages",
        "mem.daysom" to "Reserve memory based on GPU speed",
        "mem.khuc" to "Allocate buffer heaps in chunks",
        "mem.dong" to "Allocate and release buffers on demand",
        "mem.anhnguoi" to "Count textures left unbound for 60 seconds",
        "cpu.nhakhoa" to "Release uncontested locks with STLR",
        "cpu.khoathang" to "Inline lock calls through the import table",
        "gpu.bcnguoi" to "Keep original BC data in RAM until edited or copied",
        "cpu.iat" to "Predict calls through unaligned import entries",
    )

    fun description(code: String, original: String) = Look.t(original, descriptions[code] ?: code)

    private val probeTerms = listOf(
        "tín hiệu khác" to "other signal",
        "chạy được" to "works",
        "chạy sai" to "wrong result",
        "bỏ qua (không phải ARM64)" to "skipped (not ARM64)",
        "bị chặn" to "blocked",
        "địa chỉ" to "address",
        "trống" to "free",
        "đã có chủ" to "in use",
        "nhân máy" to "kernel",
        "trang nhớ" to "page size",
        "số nhân" to "CPU cores",
        "vùng ghi+chạy" to "writable and executable memory",
        "không có" to "unavailable",
        "memfd hai lối" to "dual-mapped memfd",
        "trang giờ của Windows" to "Windows time page",
        "64 KB đầu" to "first 64 KB",
        "byte cao của malloc" to "malloc high byte",
        "không ghim được" to "could not pin thread",
        "nhân" to "core",
        "đồng hồ" to "clock",
        "không" to "no",
        "có" to "yes",
    )
    private val errors = listOf(
        "không mở được phần chuyển màn" to "could not start display sharing",
        "không mở được nhật ký" to "could not open the log",
        "không mở được libvigilrun.so" to "could not start libvigilrun.so",
        "không vào được" to "could not access",
        "chương trình không chịu đóng sau 3 giây, cắt" to "forced the program to close after 3 seconds",
        "vigil: tiến trình " to "vigil: process ",
        " xong, mã " to " exited with code ",
        ", tín hiệu " to ", signal ",
    )

    fun messages(text: String) = if (Look.vi()) text else text.translated(errors)

    // Giữ nguyên tên cột trong tệp để công cụ đọc CSV cũ vẫn dùng được.
    fun csv(text: String): String {
        if (Look.vi()) return text
        val first = text.substringBefore('\n')
        val header = when {
            first.startsWith("giay,fps,") -> "seconds,fps,mean_ms,p95_ms,worst_ms,thermal_status,heat,threads,audio_underruns,audio_latency_ms" +
                first.split(',').drop(10).joinToString("") { "," + when (it) {
                    "present_ngu_ms" -> "present_sleep_ms"
                    "cho_gpu_ms" -> "gpu_wait_ms"
                    else -> it
                } }
            first.startsWith("chuong_trinh,cau_hinh,") -> "program,settings,run,code,ms,fps,cpu_ms_per_frame"
            else -> return text
        }
        return header + text.substring(first.length)
    }

    private val reportTerms = listOf(
        "buffer xếp hàng" to "queued buffers",
        "byte khỏi chép" to "bytes not copied",
        "byte nạp/lưu ô" to "tile bytes",
        "byte trả lại" to "bytes freed",
        "byte ánh xạ" to "bytes mapped",
        "lần cắt pass" to "pass breaks",
        "lần nộp" to "submissions",
        "lần đặt lại" to "resets",
        "lệnh x86" to "x86 instructions",
        "lệnh xếp hàng" to "queued commands",
        "món đã bỏ" to "discarded items",
        "mẫu thiếu" to "missing samples",
        "ns bớt yêu cầu ngủ" to "ns less sleep",
        "µs giữ khung" to "µs frame hold",
        "trung bình" to "average",
        "tắt" to "off",
        "bật" to "on",
        "nhẹ" to "low",
        "vừa" to "mid",
        "mạnh" to "high",
        "(đặt tay)" to "(manual)",
        "(đặt trong tệp)" to "(from file)",
        "lặp ước tính" to "estimated repeats",
        "khoảng" to "intervals",
    )

    private fun String.translated(terms: List<Pair<String, String>>) =
        terms.fold(this) { text, (vi, en) -> text.replace(vi, en) }

    fun probe(output: String) = if (Look.vi()) output else output.translated(probeTerms)

    // opt_report căn cột theo số ký tự. Chỉ dịch bản hiển thị, không đổi stderr.
    fun report(output: String): String {
        if (Look.vi()) return output
        return output.lineSequence().joinToString("\n") { line ->
            val code = line.substringBefore(' ')
            val note = descriptions[code]
            when {
                line.startsWith("công tắc") -> "Option         Mode Uses          Saved                   Description"
                note == null || line.length < 58 -> line.translated(reportTerms)
                else -> {
                    val state = line.substring(15, 20).trim().translated(reportTerms)
                    val gain = line.substring(34, 58).trim().translated(reportTerms)
                    val suffix = reportTerms.firstOrNull { it.first.startsWith("(") && line.endsWith(it.first) }
                    code.padEnd(15) + state.padEnd(5) + line.substring(20, 34) + gain.padEnd(24) +
                        note + (suffix?.let { " " + it.second } ?: "")
                }
            }
        }
    }

    fun failure(code: Int) = when (code) {
        -1 -> Look.t("Engine đang chạy", "The engine is already running")
        -2 -> Look.t("Thiếu đường dẫn hoặc trình chạy", "Missing path or runner")
        -3 -> Look.t("Không đủ tài nguyên để khởi động", "Not enough resources to start")
        else -> Look.t("Không khởi động được", "Could not start")
    } + " ($code)"
}
