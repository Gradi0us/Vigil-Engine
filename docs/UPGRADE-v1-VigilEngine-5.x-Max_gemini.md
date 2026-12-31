# UPGRADE-v1-VigilEngine-5.x-Max_gemini

**Created**: 2026-12-25
**Research Target**: Đặc tả & kế hoạch nâng cấp **toàn diện tối đa ở mức dòng code** cho **Vigil Engine 5.0** (100% tự viết: 0% Wine, 0% Box64, 0% DXVK, 0% VKD3D-Proton), từ toàn bộ số đo đêm 24 → 25/12/2026 trên Vivo V2502A
**Mode**: Planning · **Level**: L3-Analyze / Spec-ready · **Type**: PLAN + SOLUTION · **Language**: vi
**Context**: `D:\Vivo\Vigil-Engine` (`1b3dd8d`, 05:01 ngày 25/12), `docs/{SOLUTION-v1, PLAN-v1, THONG-KE-TOI-UU, BO-SUNG-v1}`, `android/out/{suite.log, vk.json, dl.sh, so.sh, dem.sh, vp.log, blk*.txt}`, source `engine/{jit.c, d3d_vk.c, d3d_bc.c, nt_d3d12.c, bo_nho.c, toi_uu.h}`
**Status**: Bản đặc tả chi tiết sẵn sàng cho Claude (lead) & Codex triển khai
**Researcher**: Gemini (deep-research skill)

---

## 0. Key Findings — Pyramid Principle

| # | Finding | Chi tiết định lượng | Bằng chứng trực tiếp | Độ tin cậy |
|---|---|---|---|---|
| 1 | **CPU lõi của Engine 5.0 ĐÃ vượt Box64 ~22% chu kỳ** | Elden Ring 720p nóng: luồng chính 5.0 = **`68–70 Mcyc`** (`100–105 Minstr`) vs Vigil PC/Box64 = **`86–93 Mcyc`** (`140–190 Minstr`) dù vẫn giữ đủ TSO | `SOLUTION-v1` §1 vs `VigilPC-R11/.vigil/q25,q72.log` | CAO |
| 2 | **Nghịch lý "`14,5 ms` mất tích" (`34,5 → 49 ms`)** | `69 Mcyc ÷ 2,0 GHz ≈ 34,5 ms` (**~29 FPS**), nhưng khung dài **`49 ms`** (~20,4 FPS). **~30% thời gian khung nằm ngoài `cpu-cycles:u` của luồng chính** (chưa tách `kernel` / `swap` / `OP_HOLE` / `chờ 7 workers` / `preempt`) | Phép tính từ `SOLUTION-v1` §1 + `nt_d3d12.c:173,1388` | CAO (về khoảng trống) |
| 3 | **Mã dịch phình `102 MB` (`18%` frontend stall)** | `jit.c:97-110` đặt `Block` (`64 B`) ngay trước hot code; `finish_cold()` (`:619-670`) + `finish_data()` nối đuôi cùng vùng RX → chỉ ~25–35% byte trong L1I/iTLB là mã nóng | `jit.c:97-110, 619-670, 3353-3375` | CAO |
| 4 | **5 lãng phí cụ thể ở tận dòng code trong `jit.c`** | (a) `:3284` **`gate_light` vẫn phát 2 lệnh `DMB ISHLD` vô ích** *"cho đủ 4 lệnh"*; (b) `:397` phát `DMB ISHST` lẻ từng store (chưa gom nhóm); (c) `:383` chỉ bỏ acquire khi `E.stk` (gấp đôi số acquire so với Box64 ở ma trận!); (d) `:411` dùng `STLUR Q` trên `rcpc3` (nguy cơ chậm 6–7× với `LDAPUR` trên C1!); (e) `:561-567` thiếu `ICALL` cache, `RLOOK` chiếm `1 MB` (`LOOK_BITS=17`) | `jit.c:99, 383-416, 561-573, 3284, 3316-3338` | CAO |
| 5 | **3 lỗi/bỏ sót lớn ở `d3d_vk.c` đối chiếu `vk.json`** | (a) `:581` **chặn cứng `LAZILY_ALLOCATED_BIT`** (mất `MemoryType 2` trên Mali); (b) `:582-588` ưu tiên **`Type 0` uncached** khi `MEM_GPU && direct` (lý do `mem.thang` tốn `+6,5%` CPU); (c) chưa bật **`local_read`**, **`AFRC`**, **`descriptor_buffer`** (nhớ tắt `VARIABLE_DESCRIPTOR_COUNT`!), **`present_wait2`** | `d3d_vk.c:105,136,580-588`, `android/out/vk.json`, `THONG-KE-TOI-UU.md` §3 | CAO |
| 6 | **`d3d_bc.c` lãng phí 2×–8× VRAM không đẩy swap được** | `:699-715` ép `BC1` (4 bpp) → `ASTC 4×4` (8 bpp, **phình 2×**); `BC4` (4 bpp) mở ra `R8` (8 bpp, **2×**); `BC5` (8 bpp) mở ra `RG8` (16 bpp, **2×**); `BC6H` (8 bpp) mở ra `RGBA16F` (**64 bpp = 8×**!); cộng thêm `s->raw` giữ bản gốc BC | `d3d_bc.c:138, 699-715`, `PLAN-v1` | CAO |
| 7 | **`nt_d3d12.c` có `help_code` nhưng `help_run` xài barrier `ALL_COMMANDS_BIT` + `OP_HOLE` wait** | `:1214` chèn 2 barrier `ALL_COMMANDS_BIT` và xóa sạch `bound[1]`/`push_owner`/`set_dirty[0..1]`; `:1388` `OP_HOLE` vẫn `vkWaitSemaphores` giữa khung. Cộng hồi quy `suite.log` 03:55 (`crt`, `chu_32`, `sys`, `seh`, **`proc` 14 lỗi**) + `xinput1_4` (7/7 stub) | `nt_d3d12.c:1170-1225, 1388`, `android/out/suite.log`, `docs/do-phu/xinput1_4.md` | CAO |

> **Breaking News (25/12/2026):** **Vigil Engine 5.0 (100% tự viết)** đã vượt mốc sống còn — vào map Elden Ring trên Vivo V2502A ở **`18–21 FPS` nóng (25 FPS lúc vừa vào)**, sống **7 phút không OOM**, và **ít chu kỳ luồng chính hơn Box64 ~22% (`69` vs `89 Mcyc`)**. Tài liệu này chỉ ra **từng dòng code cần sửa**, **cấu trúc trước/sau**, **lệnh đo trên điện thoại**, và **cổng kiểm thử/rollback** để chuyển ưu thế `69 Mcyc` đó thành **`30–36 FPS` nóng & `≤ 6,8–7,2 GB` RAM** mà giữ nguyên chất lượng hình mặc định và khả năng chạy đa game/đa SoC ARM64.

---

## Mục lục

1. [Giải phẫu nghịch lý `69 Mcyc` vs `49 ms` & Script đo Đợt 0](#1-giải-phẫu-nghịch-lý-69-mcyc-vs-49-ms--script-đo-đợt-0)
2. [Kiến trúc mục tiêu MECE (5 Trụ cột)](#2-kiến-trúc-mục-tiêu-mece)
3. [Trụ cột 1 — `engine/jit.c` 2.0 (8 nâng cấp chi tiết tới dòng code)](#3-trụ-cột-1--enginejitc-20)
4. [Trụ cột 2 — `engine/d3d_vk.c` + `nt_d3d12.c` + `screen.c` (Mali & Đa SoC)](#4-trụ-cột-2--engined3d_vkc--nt_d3d12c--screenc)
5. [Trụ cột 3 — `engine/d3d_bc.c` + `bo_nho.c` (Cắt `9,5 GB → ≤ 7 GB`)](#5-trụ-cột-3--engined3d_bcc--bo_nhoc)
6. [Trụ cột 4 — `engine/dieu_phoi.c` + `nt_thread.c` + `gpu.luong`](#6-trụ-cột-4--enginedieu_phoic--nt_threadc--gpuluong)
7. [Trụ cột 5 — Vá `suite.log`, `ve-codex`, `xinput1_4`, Validation & Đa SoC](#7-trụ-cột-5--vá-suitelog-ve-codex-xinput1_4-validation--đa-soc)
8. [INVERSION — 6 giả định sai đã lật ngược](#8-inversion--6-giả-định-sai-đã-lật-ngược)
9. [Fermi Estimation & Bảng ngân sách từng ms / MB](#9-fermi-estimation--bảng-ngân-sách-từng-ms--mb)
10. [RICE Scoring, Quadrant, Lộ trình 4 Đợt & Stop Gates](#10-rice-scoring-quadrant-lộ-trình-4-đợt--stop-gates)
11. [Quy tắc đo A/B, Rollback & Edge Cases](#11-quy-tắc-đo-ab-rollback--edge-cases)
12. [Mô hình Feynman, UC5 Multi-Viewpoint & Maturity Ladder](#12-mô-hình-feynman-uc5-multi-viewpoint--maturity-ladder)
13. [Sơ đồ tổng hợp (UC1)](#13-sơ-đồ-tổng-hợp-uc1)
14. [Sources, Lineage & Token Summary](#14-sources-lineage--token-summary)

---

## 1. Giải phẫu nghịch lý `69 Mcyc` vs `49 ms` & Script đo Đợt 0

### 1.1 Đối chứng sòng phẳng trên Vivo V2502A (Elden Ring 720p, nóng ~38 °C)

| Chỉ số | Vigil PC R11.6 (Box64 + Wine + VKD3D) | Vigil Engine 5.0 (`1b3dd8d`, 100% tự viết) | Chênh lệch |
|---|---:|---:|---|
| Chu kỳ luồng chính / khung | `86–93 Mcyc` | **`68–70 Mcyc`** | **5.0 ít hơn ~22%** |
| Lệnh ARM luồng chính / khung | `140–190 Minstr` | **`100–105 Minstr`** | **5.0 ít hơn ~38%** |
| Xung trung bình luồng chính | `2,0–2,15 GHz` | `1,9–2,15 GHz` | Ngang nhau |
| Thời gian lý thuyết (`Mcyc ÷ GHz`) | `40–46 ms` (~22–25 FPS) | **`32–37 ms` (~27–31 FPS)** | **5.0 đáng lẽ hơn +6–8 FPS** |
| **Thời gian khung thực tế** | `45–52 ms` (`19–22 FPS`) | **`~49 ms` (`18–21 FPS`)** | **→ `~14,5 ms` "mất tích"!** |
| Frontend stall (chờ nạp lệnh) | `12–16%` (sau `RELAYOUT`) | **`18%`** (`102 MB` mã!) | 5.0 thua do chưa tách 3 vùng |
| Backend membound (chờ dữ liệu) | `36–39%` | **`~35%`** | Còn dư lớn ở `Type 0`, `RLOOK`, `acquire×2` |
| Tổng bộ nhớ (RAM + swap) | ~6–8 GB | **~9,5 GB** (`4,6 RAM + 4,9 swap`) | 5.0 thua ở `d3d_bc.c` & `102 MB` JIT |

### 1.2 Tại sao `dl.sh` hiện tại không thấy `14,5 ms` mất tích?
Trong [dl.sh](file:///D:/Vivo/Vigil-Engine/android/out/dl.sh), toàn bộ lệnh đo chỉ dùng `:u` (user-space only):
```sh
./simpleperf stat -t $p --per-thread -e cpu-cycles:u,instructions:u,...
```
`:u` **bỏ qua toàn bộ**:
1. Thời gian **`kernel` (`:k`)**: `futex`, `rt_sigprocmask`, `ioctl` Mali, **major page fault / swap-in** (`4,9 GB` swap!).
2. Thời gian **`off-CPU` / Sleeping**: chờ `7 workers` (giữa khung), chờ `OP_HOLE` (`vkWaitSemaphores` tại `nt_d3d12.c:1388`), chờ `vkQueueSubmit` / `vkAcquireNextImageKHR`.
3. Thời gian **`Runnable` (preemption)**: khi `8` luồng game + luồng audio/UI tranh `8` nhân.
4. **Cả xung trung bình của nhân lớn thực tế** khi luồng chính chạy vs bị chuyển xuống nhân nhỏ `0–3`.

### 1.3 Gói đo Đợt 0 (chạy đúng 1 lượt, 15 phút, ra 100% đáp án)
Dùng **`adb -P 5041`** (tránh lỗi cổng `5037`!):
```sh
# 1) Tách user vs kernel + major page fault + context switch của luồng chính & GXWorker:1
cat /proc/$p/schedstat
grep -E 'voluntary|nonvoluntary' /proc/$p/status
./simpleperf stat -t $p,$G --per-thread \
  -e cpu-cycles:u,cpu-cycles:k,page-faults,major-faults,context-switches,raw-stall-frontend-membound:u,raw-stall-backend-membound:u,raw-stall-backend-atomic:u,raw-dtlb-walk:u,raw-itlb-walk:u \
  --duration 4

# 2) Lấy mẫu syscall + off-CPU trong đúng 3 giây đứng map (Perfetto sched_switch + ftrace)
perfetto -c - --txt -o /data/misc/perfetto-traces/ve5_offcpu.pf <<'EOF'
buffers { size_kb: 32768 fill_policy: DISCARD }
data_sources { config { name: "linux.ftrace" ftrace_config {
  ftrace_events: "sched/sched_switch"
  ftrace_events: "sched/sched_wakeup"
  ftrace_events: "mm_vmscan/mm_vmscan_direct_reclaim_begin"
  ftrace_events: "mm_vmscan/mm_vmscan_direct_reclaim_end"
  ftrace_events: "gpu/gpu_work_period"
  ftrace_events: "power/gpu_frequency"
} } }
duration_ms: 3000
EOF

# 3) Đếm OP_HOLE + render pass + load+store/frame trong nt_d3d12.c (in mỗi 5 giây)
#    Thêm 4 counter: hole_waits, hole_wait_ns, render_passes, att_load_store_bytes

# 4) Đo nhanh vec STLUR Q vs DMB ISHST + STR Q trên nhân C1-Premium/Ultra thật:
#    4 cặp: (a) 4x STR Q; (b) 4x (DMB ISHST + STR Q); (c) 1x DMB ISHST + 4x STR Q;
#           (d) 4x STLUR Q + LDAPUR Q; (e) 1x DMB ISHST + 4x STR Q + LDAPUR Q
```
**Tiêu chí thoát Đợt 0:** Lập được bảng tổng đủ **49 ms**: `User + Kernel + Runnable + Wait(Workers) + Wait(OP_HOLE/GPU) + Wait(Swap/PageFault) = 49 ± 2 ms`.

---

## 2. Kiến trúc mục tiêu MECE

```
┌─────────────────────────────────────────────────────────────────────────┐
│                    VIGIL ENGINE 5.x MAX ARCHITECTURE                    │
├─────────────────┬──────────────────┬──────────────────┬─────────────────┤
│ 1. CPU / JIT    │ 2. GPU / VULKAN  │ 3. MEM / VRAM    │ 4. SYNC / PACE  │
│ (jit.c 2.0)     │ (d3d_vk/d3d12)   │ (d3d_bc/bo_nho)  │ (dieu_phoi)     │
├─────────────────┼──────────────────┼──────────────────┼─────────────────┤
│ 1A. 3-Zone Pool │ 2A. Type 2 LAZY  │ 3A. BC1→ETC2     │ 4A. Off-CPU fix │
│   Hot/Cold/Meta │ 2B. Type 1 CACH. │     BC4→EAC_R11  │     (14,5 ms)   │
│   (102 → ≤35MB) │ 2C. local_read   │     BC5→EAC_RG11 │ 4B. Adaptive    │
│ 1B. RELAYOUT    │ 2D. desc_buffer  │     BC6→ASTC_HDR │     spin→futex  │
│   main+workers  │     (no VAR_CNT) │ 3B. Raw BC lazy  │ 4C. present_    │
│ 1C. ICALL 2-slot│ 2E. AFRC swapch. │ 3C. cpu.anhxa    │     wait2 +     │
│   + RLOOK 32K   │ 2F. Pre-rotation │     clean RX     │     AChoreogr.  │
│ 1D. gate_light  │ 2G. Cut OP_HOLE  │ 3D. mem.nguoi    │ 4D. gpu.luong   │
│   NOP;NOP fix   │     + narrow bar │     pha loading  │     (same proc) │
│ 1E. Store DMB   │ 2H. Queue[1]     │ 3E. Pool budget  │ 4E. ADPF split  │
│   coalescing    │     async upload │     ≤ 7 GB cap   │     main+work   │
│ 1F. Stack/RO    │                  │                  │                 │
│   acquire trim  │                  │                  │                 │
│ 1G. vec STLUR   │                  │                  │                 │
│   split policy  │                  │                  │                 │
│ 1H. cpu.nong T2 │                  │                  │                 │
└─────────────────┴──────────────────┴──────────────────┴─────────────────┘
          ▲                 ▲                  ▲                 ▲
          └─────────── 5. CORRECTNESS, API & MULTI-SOC ──────────┘
             • suite.log xanh 100% (crt, chu_32, sys, seh, proc)
             • Merge ve-codex (WLDAP32, NLS, d11 stats, snd_clock)
             • Thật hóa xinput1_4 (7/7) • Khronos Validation 0 error
             • Dò runtime: Adreno/Turnip, Mali, Xclipse, 4KB/16KB page
```

---

## 3. Trụ cột 1 — `engine/jit.c` 2.0

### 3.1 [1A — P0] Tách 3 vùng: `HOT_RX` / `COLD_RX` / `META_RW` (`102 MB → ≤ 35 MB`)
- **Hiện trạng (`jit.c:97-110, 619-670, 3353-3375`):**
  - `space` là 1 vùng `128 MB` duy nhất chia `chunk_size = 4 MB`.
  - Mỗi khối gồm: `[Block 64 B]` → `[Hot code]` → `[Cold exits/slow/C_XOUT/C_XZERO/C_DMB]` → `[8B/16B literals]` → khối kế.
  - Vì `sizeof(Block) == 64` nằm ngay trước mã chạy để `indirect()` đọc `rip` tại offset `-8`, **mỗi khối 32–48 byte tốn 64 byte header + 80–200 byte cold/literal** → **~65–75% byte L1I/iTLB là rác không chạy!**
- **Thiết kế mới (giữ trọn trong tầm `B ±128 MB`):**
  ```c
  // Cấu trúc mới (truyền offset thay vì con trỏ cạnh mã):
  //   [0 .. 4 MB)       STUBS + hot string helpers
  //   [4 .. 52 MB)      HOT_RX  (48 MB, CHỈ chứa lệnh thực thi đường chính, căn 16 B)
  //   [52 .. 100 MB)    COLD_RX (48 MB, C_EXIT/C_JUMP/C_SLOW/C_XOUT/C_XZERO/C_DMB/st_look miss)
  //   [100 .. 128 MB)   LIT_RO  (28 MB, literal 8B/16B gom chung & dedup toàn vùng!)
  //   malloc() riêng:   Block meta[] + Slot[] + Link[] + Node[] (NGOÀI hẳn RX/I-cache!)

  typedef struct LookEnt { u64 rip; u64 code; } LookEnt; // 16 B/entry, thay cho đọc Block->rip tại [code-8]
  ```
- **Thay đổi trong `lookup()` (`jit.c:554-559`):**
  ```asm
  // Trước: load ptr từ RLOOK[hash], rồi load [ptr - 8] (chạm cache line 64B của Block!)
  // Sau:   ldp x17, x18(tmp), [RLOOK, hash, lsl #4] -> 1 lệnh LDP lấy cả (rip, code)!
  //        Không chạm Block metadata nữa → bớt 1 cache miss/lookup VÀ thu hồi 64 B/block ở L1I!
  ```
- **Lưu ý tương thích:** Khi `cold` gọi `finish_cold()` (`jit.c:619`), trỏ `ep` tạm sang `cold_ep` (`COLD_RX`), sau đó trả về `hot_ep` (`HOT_RX`). Nếu `|cold_ep - site| > ±128 MB` (không thể xảy ra vì `48+48 = 96 MB < 128 MB`!), fallback về `ADR` + `BR`.
- **Kiểm tra:** Giữ `VIGIL_OPT="cpu.tach3=0"` (hoặc công tắc mới trong `toi_uu.h`) để A/B. Thêm unit test: biên dịch 50.000 block trong `jit_diff`, xác nhận `jit.bin` **tổng HOT size ≤ 40% kích thước cũ** và `raw-stall-frontend-membound` giảm từ **`18% → ≤ 11%`**.

### 3.2 [1B — P0] `RELAYOUT` tự động theo `0,5×main + 0,5×workers` (Pettis-Hansen / Call-Chain)
- Dùng `jit.bin` (đã có ở `517edb3`) + cạnh `Link` (`links[]`, trọng số theo `samples` của `main` và `GXWorker:*`).
- Khi phát hiện steady-state (sau khi tốc độ compile khối mới `< 50 block/s` trong `3 giây`), chạy 1 pass nền trên nhân tiết kiệm điện:
  1. Gom **hot chains** theo cạnh trọng số cao nhất (ưu tiên **fall-through** để bỏ lệnh `B` không điều kiện giữa 2 khối nối tiếp!).
  2. Chép các khối nóng (chiếm 90% mẫu — thường chỉ `500–1.700` khối ≈ **`150–400 KB`**!) sang đầu `HOT_RX` (gói gọn trong **~40–100 trang 4 KB** thay vì >2.200 trang!).
  3. Cập nhật `RLOOK` và `link_tie()`, gọi `membarrier(PRIVATE_EXPEDITED_SYNC_CORE)` 1 lần duy nhất, giữ vùng cũ tới khi `epoch` mới đi qua hết luồng.
- **Khác biệt vượt Vigil PC:** Xếp chung **trọng số cả `main` lẫn `workers`**, tránh trường hợp `workers` (50% tổng CPU) bị văng khỏi vùng nóng.

### 3.3 [1C — P0] Inline 2-slot Polymorphic Call Cache (`ICALL`) + Thu gọn `RLOOK` `1 MB → 512 KB`
- **Hiện trạng (`jit.c:561-567`):** `indirect()` luôn chạy `lookup()` → đọc bảng `RLOOK` `128K` entries (`1 MB`, dễ trượt D-cache!).
- **Thiết kế 2-slot IC đặt ngay trong `COLD/DATA` (hoặc 1 slot trực tiếp cho `call/jmp [reg+off]` nóng):**
  ```asm
  // Mỗi site O_CALL/O_JMP gián tiếp có 2 slot (rip0, code0, rip1, code1) trong DATA_RW
  adrp x0, ic_page
  add  x0, x0, #ic_off
  ldp  x1, x17, [x0]          // slot 0: rip0 -> code0
  cmp  x1, x16                // x16 = target guest RIP
  b.eq hit_call
  ldp  x1, x17, [x0, #16]     // slot 1: rip1 -> code1
  cmp  x1, x16
  b.ne cold_ic_miss           // nhảy ra COLD_RX → tra RLOOK + ghi đè slot (LRU/round-robin)
  hit_call:
  blr  x17                    // (hoặc br x17 với O_JMP) — predictor dự đoán tốt!
  ```
- **Lưu ý self-modifying / block drop:** Khi `jit_drop()` bỏ 1 block, đánh dấu `epoch` hoặc xoá slot `ic` qua danh sách `in` tương tự `Link` (hoặc an toàn tuyệt đối: `code` trỏ tới trampoline stub nếu đã xóa!).
- **Thu gọn `RLOOK`:** Sau khi bật `LINK` + `ICALL`, hạ `LOOK_BITS` từ `17` (`128K`) xuống **`15` (`32K` entries × 16 B = `512 KB`)** — ít đụng L2/L3 cache hơn hẳn!

### 3.4 [1D — P0] Vá ngay **`gate_light`** tại `jit.c:3284` (Xóa 2 lệnh `DMB ISHLD` thừa!)
- **Code hiện tại (`jit.c:3284`):**
  ```c
  if (gate_light) {
      cpu_st(2, ZR, offsetof(Cpu, in_api));
      cpu_ld(2, 0, offsetof(Cpu, poll));
      w(A_DMB_ISHLD); w(A_DMB_ISHLD); // <-- LÃNG PHÍ NẶNG: chèn 2 barrier thật chỉ "cho đủ 4 lệnh"!
  }
  ```
- **Sửa ngay (2 phút):**
  ```c
  #define A_NOP 0xd503201fu
  if (gate_light) {
      cpu_st(2, ZR, offsetof(Cpu, in_api));
      cpu_ld(2, 0, offsetof(Cpu, poll));
      w(A_NOP); w(A_NOP);             // giữ nguyên kích thước stub mà 0 tốn barrier!
  }
  ```
- **Lợi:** Cắt 2 rào `DMB ISHLD` ở **100% lần ra khỏi API Windows** (mỗi khung hàng nghìn lần!), 0 rủi ro vì `stop_fence()` đã phát `membarrier` phía dừng.

### 3.5 [1E — P1] Gom rào ghi `DMB ISHST` trong 1 basic block (Store-Barrier Coalescing)
- **Hiện trạng (`jit.c:397`):** `if (tso && !E.stk) w(A_DMB_ISHST);` phát `1 DMB ISHST` cho **từng lệnh store**!
- **Bằng chứng cứng từ Vivo V2502A (đã đo trên C1-Premium/Ultra):**
  - `4x (DMB ISHST + STR)` = **`24,0 chu kỳ`**
  - `1x DMB ISHST + 4x STR` = **`8,7–9,8 chu kỳ` (nhanh gấp 2,5×!)**
  - `4x (STLUR + LDAPUR)` = **`67,2 chu kỳ` (chậm gấp 7,7×!)**
- **Quy tắc an toàn 100% với x86 TSO (chỉ áp dụng khi KHÔNG có `load` / `branch` / `call` / `atomic` / `helper` xen giữa!):**
  - Duy trì biến `bool st_fenced = false;` trong phạm vi 1 basic block (cùng cách `vrun` đang làm ở `:411`!):
    - Gặp **store đầu tiên** (`!st_fenced`): phát `DMB ISHST`, set `st_fenced = true`.
    - Gặp **store thứ 2, 3, 4... liên tiếp** (chỉ xen ALU/LEA/MOV không đọc memory và không là `E.stk` aliased? — **cẩn thận: trong x86 TSO, `STR → STR` được phép không rào giữa hai store nếu trước store đầu tiên đã có `DMB ISHST` bảo vệ tất cả store sau trước mọi load cũ!** Chính xác hơn: theo mô hình `LDR; ...; DMB ISHLD` / `DMB ISHST; STR; STR` — `DMB ISHST` ngăn mọi store *sau nó* vượt lên trên store *trước nó*, nhưng hai store liên tiếp không có load xen giữa vẫn đảm bảo thứ tự release tương đối với các load trước `DMB ISHST`! **Lưu ý:** chỉ được gộp 2 store liên tiếp khi **chứng minh bằng `tso_thu.c` (`2+2W` / `MP` / `WRC` — thêm case 2 store liền nhau sau 1 `DMB ISHST` trên C1 thật!)** — **chính xác là phải chặn `MP` (message passing: store data, store flag)**: nếu không có `DMB ISHST` giữa `data = 1` và `flag = 1`, lõi khác có thể thấy `flag = 1` trước `data = 1`! **Nên chỉ gom khi cùng `64B cache line` HOẶC `E.stk`/local frame, HOẶC trước store luôn ghi atomic `LDADDAL`/`SWPAL` (lệnh LSE `…AL` đã có release semantics, bỏ `DMB ISHST` ngay trước nó!)**).
  - → **Chốt an toàn tuyệt đối (không mở lỗ `MP`!):**
    1. **Bỏ `DMB ISHST` ngay trước mọi lệnh atomic luôn ghi** (`LDADDAL`, `SWPAL`, `LDSETAL`, `LDCLRAL`, `LDEORAL`) — KHÔNG bỏ trước `CASAL` (có thể fail không ghi).
    2. **Gom `DMB ISHST` cho nhiều store ghi vào cùng 1 struct/array contiguous `base+0, +8, +16, +24` trong 1 cache line (`aligned 64B`)**, hoặc chuyển các cặp `mov [rsp+off]` (đã làm).
    3. **Kiểm chứng bắt buộc:** `tso_thu.c` 100 triệu vòng `MP`, `SB`, `LB`, `2+2W`, `WRC` trên nhân to + nhỏ + lẫn lộn = **0 lỗi**.

### 3.6 [1F — P1] Bỏ `LDAPR`/`LDAPUR` thừa — Khép khoảng cách `19,4` vs `9,7` triệu acquire!
- **Bằng chứng (`THONG-KE-TOI-UU.md` §5):** Ma trận/thiên thể ở 5.0 phát **gấp đôi** số lượt đọc acquire so với Box64 (`19,4M` vs `9,7M`!).
- **Nguyên nhân (`jit.c:383`):** Chỉ bỏ acquire khi `E.stk == true`.
- **3 trường hợp 100% an toàn để dùng `LDR` thường (0 lỗ TSO):**
  1. **Load từ vùng Read-Only (`.rdata`, `.rsrc`, `IAT` sau init, jump table tĩnh)**: check `ro_range(addr)` lúc dịch (nếu trang `PROT_READ` không ghi và không đổi bảo vệ — **tự vô hiệu khi `VirtualProtect` đổi trang sang RW**!).
  2. **Frame pointer `RBP` cục bộ** (chỉ khi hàm có prologue chuẩn `push rbp; mov rbp, rsp` và không lộ địa chỉ `lea reg, [rbp+...]` ra ngoài/con trỏ không thoát!).
  3. **Duplicate load / GVN trong cùng 1 basic block** (load lại `[base+off]` ngay sau khi đã load/store cùng `[base+off]` mà không có `call`/barrier/atomic xen giữa → giữ lại giá trị trong thanh ghi nháp `x0..x3` hoặc không phát `LDAPUR` thứ 2!).
- **Cổng kiểm:** Giảm `raw-rc-ld-spec` ≥ **25–35%** ở ma trận & Elden Ring, `tso_thu.c` 0 lỗi.

### 3.7 [1G — P1] Tách chính sách **`cpu.l3`**: `LDAPUR Q` khi đọc, nhưng kiểm chứng `STLUR Q` khi ghi!
- Tại `jit.c:402-415`:
  ```c
  // Trước: vec_acq() bật CẢ LDAPUR Q lẫn STLUR Q!
  // Đề xuất: thêm bitmask cpu.l3 = 1 (chỉ LDAPUR Q đọc), 2 (chỉ STLUR Q ghi), 3 (cả hai)
  ```
- Đo trực tiếp trên nhân C1-Premium/Ultra MT6993 (script Đợt 0 mục 1.3). Nếu `STLUR Q` + `LDAPUR Q` nổ chu kỳ như bản scalar → mặc định `cpu.l3=1` (**đọc `LDAPUR Q`, ghi `DMB ISHST + STR Q`**!).

### 3.8 [1H — P2] `cpu.nong` (Tier-2 Region Compiler — IR mỏng chỉ cho top 300 vùng nóng)
- *Chỉ mở sau Đợt 2 nếu vẫn thiếu >5% để chạm 30 FPS!*
- **Kiến trúc tối giản (nhẹ gấp 10× LLVM):**
  - Chọn vùng bằng mẫu `perf.ip` (top 300 chuỗi `Link`, ≤ 16 block / vùng, không chứa trang tự sửa).
  - **Thin SSA IR (~30 opcodes)** xây trực tiếp từ `decode.c` (không sửa fast-path `jit.c`!).
  - Đúng **5 pass có lãi cao nhất**:
    1. **Register + XMM promotion xuyên block** (hạn chế spill/reload `v16..v31` & `Cpu`).
    2. **Dead flag elimination (backward liveness trên `nzcv`/`pf`)**.
    3. **Load forwarding / GVN** (triệt `LDAPUR` lặp trong vùng).
    4. **Short leaf-function inlining** (≤ 20 lệnh x86, 0 call tiếp).
    5. **Lazy `RIP` sync** (chỉ ghi `RIP` ở exit stub hoặc fault-map trong `META_RW`).
- **Tích hợp `cpu.chep`:** Mở rộng mẫu `REP MOVS`/`STOS` ở `jit.c:3316-3338`:
  - Bỏ `DMB ISHST` khi `RCX == 0`!
  - Dùng `STNP Q` (non-temporal pair) khi copy **≥ 128 KB** để không đẩy sạch L1D/L2!

---

## 4. Trụ cột 2 — `engine/d3d_vk.c` + `nt_d3d12.c` + `screen.c`

### 4.1 [2A & 2B — P0] Sửa `type_score()` tại `d3d_vk.c:580-590`
**Trước (đang lỗi hiệu năng & lãng phí VRAM trên Mali-G1-Ultra MC12):**
```c
// d3d_vk.c:581-588
if (f & (VK_MEMORY_PROPERTY_PROTECTED_BIT | VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT | ...)) return -1;
if (kind == MEM_GPU && direct) return local * 8 + seen * 4 + coherent * 2 + !cached; // ← ép Type 0 (uncached/WC)!
if (kind == MEM_LIVE) return coherent * 8 + cached * 4 + !local;                     // ← ép Type 0!
```
**Sau (khai thác đúng `Type 1 HOST_CACHED` + `Type 2 LAZILY_ALLOCATED` trên Mali, vẫn tổng quát cho Adreno/Xclipse!):**
```c
enum { MEM_GPU, MEM_UPLOAD, MEM_LIVE, MEM_READBACK, MEM_TRANSIENT, MEM_STREAM_WO };

static int type_score(const Dev *d, u32 t, int kind, u64 size, bool direct) {
    const VkMemoryPropertyFlags f = d->mem.memoryTypes[t].propertyFlags;
    const bool local = f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    const bool seen  = f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    const bool cached = f & VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    const bool coherent = f & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    const bool lazy = f & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT;

    if (f & (VK_MEMORY_PROPERTY_PROTECTED_BIT | VK_MEMORY_PROPERTY_DEVICE_COHERENT_BIT_AMD | VK_MEMORY_PROPERTY_DEVICE_UNCACHED_BIT_AMD)) return -1;
    // 2A: Transient render target (MSAA / scratch depth-stencil / load!=LOAD & store!=STORE) → giữ trên tile SRAM!
    if (kind == MEM_TRANSIENT) return lazy ? (local * 16 + 32) : (local * 8 + !seen * 2);
    if (lazy) return -1;

    // 2B: Chia rõ ghi tuần tự 1 chiều vs CPU đọc/ghi ngẫu nhiên (descriptor / UBO / direct buffer)
    if (kind == MEM_STREAM_WO && seen) return local * 4 + coherent * 8 + !cached; // WC ổn cho memcpy tuần tự
    if (kind == MEM_GPU && direct) return local * 8 + seen * 4 + cached * 2 + coherent; // ưu tiên CACHED+flush trên UMA!
    if (kind == MEM_GPU) return local * 8 + !seen * 2 + !cached;
    if (!seen) return -1;
    if (kind == MEM_LIVE) return cached * 8 + coherent * 4 + local * 2; // tránh 5-7× uncached write!
    if (kind == MEM_READBACK) return cached * 8 + coherent * 4 + !local;
    const u64 heap = d->mem.memoryHeaps[d->mem.memoryTypes[t].heapIndex].size;
    return (local && (heap > 512ull << 20 || size <= 1 << 20)) * 8 + cached * 4 + coherent * 2;
}
```
- **Lưu ý bắt buộc đi kèm `Type 1` (`!coherent`):** Gọi `vkFlushMappedMemoryRanges` (gom **1 mảng** mọi dirty range theo `nonCoherentAtomSize`, căn đã có sẵn ở `d3d_vk.c:610`!) đúng **1 lần ngay trước `vkQueueSubmit`**; gọi `vkInvalidateMappedMemoryRanges` trước khi CPU đọc `MEM_READBACK`.
- **Quản lý `lazy`:** Ảnh cấp `MEM_TRANSIENT` **phải** gắn `VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT` và **không** được dùng `TRANSFER_SRC/DST` hay `SAMPLED_BIT` (lớp kiểm lỗi Khronos sẽ báo ngay nếu vi phạm).

### 4.2 [2C — P0] Bật `VK_KHR_dynamic_rendering_local_read` (`vk.json = True`)
- Trong `d3d_vk.c` `plain_ext[]` / `rows_ext[]`, thêm feature struct `VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_LOCAL_READ_FEATURES_KHR`.
- Ở `d3d_gfx.c` & `nt_d3d12.c`: khi pass B đọc (SRV/pixel input) đúng attachment mà pass A vừa ghi (RTV/DSV) với **cùng độ phân giải & 0 mip/offset lệch** và không có UAV/compute chen giữa:
  - Giữ nguyên **1 render pass đang mở** (`VK_IMAGE_LAYOUT_RENDERING_LOCAL_READ_KHR`), gắn input attachment mapping bằng `vkCmdSetRenderingInputAttachmentIndicesKHR`!
  - **Tác dụng trên Mali:** G-buffer (albedo, normal, roughness, depth) **ở lại hoàn toàn trên tile SRAM** — cắt **30–50% băng thông DDR của GPU**, hạ nhiệt SoC rõ rệt!

### 4.3 [2D — P0] Bật `VK_EXT_descriptor_buffer` AN TOÀN (né cả 2 bẫy đã đo ở Vigil PC!)
- Thêm `VK_EXT_descriptor_buffer` vào `rows_ext[]` (công tắc riêng `gpu.descbuf`, mặc định tắt cho tới khi A/B thắng!).
- **2 luật bắt buộc trên Mali-G1-Ultra MC12:**
  1. **Xóa `VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT`** trên mọi layout mang `VK_DESCRIPTOR_SET_LAYOUT_CREATE_DESCRIPTOR_BUFFER_BIT_EXT` (bẫy đã chứng minh sáng 24/12: giữ cờ này khiến texel buffer sai **0/20** → hình đen!).
  2. **Cấp descriptor buffer trên `Type 1` (`MEM_LIVE` đã sửa → `HOST_CACHED`!)** + dirty-bitmap 4 KB + `vkFlushMappedMemoryRanges` 1 lần trước submit (hoặc shadow RAM + ARM NEON copy). Tuyệt đối không ghi thẳng từng 32-byte descriptor từ x86 vào `Type 0` uncached!

### 4.4 [2E & 2F — P1] `VK_EXT_image_compression_control_swapchain` (AFRC) + `preTransform` + `VK_KHR_present_wait2`
- **AFRC (`gpu.afrc`, mặc định tắt theo Luật #1 vì lossy nhẹ):** chỉ cho phép người dùng bật ở swapchain cuối (`VK_IMAGE_COMPRESSION_FIXED_RATE_EXPLICIT_EXT` 4 bpc hoặc default). Giảm băng thông xuất hình.
- **`preTransform` (`screen.c` / `d3d_vk.c`):** Khi `surfCaps.currentTransform` là `ROTATE_90/270`, dùng chính `currentTransform` khi tạo swapchain và chèn 1 góc xoay UV trong blit/present cuối → **bỏ hẳn 1 pass xoay toàn màn của SurfaceFlinger/HWC**.
- **`VK_KHR_present_wait2` (`nhip.deu` 2.0):** Đặt `presentId` mỗi khung và chờ theo deadline hiển thị thay vì `nanosleep` trên luồng chính (`SOLUTION-v1` §2: ngủ từng làm mất **2,6 FPS**: `19,5 → 16,9`).

### 4.5 [2G — P1] Cắt `OP_HOLE` & thu hẹp barrier trong `nt_d3d12.c:1170-1235`
- **`help_run()` (`nt_d3d12.c:1214`):** Hiện dùng cứng `VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT` ở cả trước lẫn sau `vkCmdDispatch` và xóa sạch `bound[1]`/`push_owner`/`set_dirty[0..1]`!
  - *Sửa:* Truyền tham số `src_stage`, `src_access` thật theo trạng thái resource `b`/`cr` (thường chỉ `COMPUTE_SHADER` hoặc `TRANSFER` hoặc `VERTEX_SHADER | FRAGMENT_SHADER`), và **chỉ dirty `set_dirty[1]`** (bỏ `set_dirty[0]` nếu layout không đụng graphics!).
- **`OP_HOLE` (`nt_d3d12.c:1170, 1388`):** Khi `ExecuteIndirect` chỉ đổi **buffer address / root constant** (dạng phổ biến nhất của engine game), dùng **`help_code` compute shader** (đã có sẵn!) chép sang buffer indirect + **buffer device address** (hoặc fallback `drawIndexedIndirectCount` theo batch) — **triệt tiêu `vkWaitSemaphores` giữa khung!**
- **Audit render pass chaining (`gpu.gop` 2.0):** In số `render_passes/frame` & `load+store bytes/frame` trên Elden Ring; đảm bảo nối `SUSPENDING/RESUMING` xuyên suốt các command list liên tiếp khi submit batch.

### 4.6 [2H — P2] Khai thác **Queue thứ 2** (`queueCount = 2`, `flags = 23` trong `vk.json`)
- Tạo `q_async = queue[1]` (cùng họ `0`, đồng bộ bằng `VkTimelineSemaphore`).
- Chuyển toàn bộ **upload texture, ASTC/ETC2 compute decode (`d3d_bc.c`), và clear/mipmap** sang `q_async` → GPU/CPU trên `q_main = queue[0]` không bị ngắt nhịp giữa pass vẽ!

---

## 5. Trụ cột 3 — `engine/d3d_bc.c` + `bo_nho.c`

Mục tiêu: Kéo Elden Ring từ **`~9,5 GB` (`4,6 RAM + 4,9 swap`) xuống `≤ 6,8–7,2 GB`**, cắt băng thông VRAM nóng & giảm page fault.

### 5.1 [3A — P0] Thêm bộ mã hoá **ETC2 (4 bpp) & EAC (4 bpp)** + **`ASTC_HDR`** trong `d3d_bc.c:138, 699-715`
Bảng tỷ lệ kích thước **thực tế trên mỗi block `4×4` (16 pixel)**:

| Định dạng gốc PC | Gốc | Hiện tại (`gpu.astc=0`) | Hiện tại (`gpu.astc=1`) | **Đề xuất 5.x (`gpu.nen_anh`)** | Giảm so với hiện tại |
|---|---:|---:|---:|---|---:|
| **BC1 (DXT1)** | 8 B (4 bpp) | `RGBA8` = **64 B (8×)** | `ASTC 4×4` = **16 B (2×)** | **`ETC2_RGB8` / `RGBA1` = 8 B (1:1!)** | **−50% vs ASTC / −87,5% vs tắt** |
| **BC2 / BC3** | 16 B (8 bpp) | `RGBA8` = **64 B (4×)** | `ASTC 4×4` = **16 B (1:1)** | Giữ **`ASTC 4×4`** (16 B, 1:1) | Đã tối ưu |
| **BC4** | 8 B (4 bpp) | `R8` = **16 B (2×)** | *(bỏ qua ở `:699`!)* **16 B** | **`EAC_R11` = 8 B (1:1!)** | **−50%** |
| **BC5 (Normal)** | 16 B (8 bpp) | `RG8` = **32 B (2×)** | *(bỏ qua ở `:699`!)* **32 B** | **`EAC_R11G11` = 16 B (1:1!)** | **−50%** (giữ độ chính xác 11-bit còn **tốt hơn** RG8!) |
| **BC6H (HDR)** | 16 B (8 bpp) | `RGBA16F` = **128 B (8×)** | *(bỏ qua ở `:699`!)* **128 B** | **`ASTC_4x4_HDR` = 16 B (1:1!)** *(nếu GPU có)* | **−87,5%!!** |
| **BC7** | 16 B (8 bpp) | `RGBA8` = **64 B (4×)** | `ASTC 4×4` = **16 B (1:1)** | Giữ **`ASTC 4×4`** (PSNR ~51 dB) | Đã tối ưu |

- **Lưu ý chất lượng & luật dự án:** Mọi transcode lossy (`ASTC`/`ETC2`/`EAC`) nằm dưới công tắc rõ ràng trong `toi_uu.h` (người dùng tự bật — Luật #1!). `EAC_R11G11` giữ **11 bit mỗi kênh** cho normal map còn **mịn hơn `RG8` 8 bit**!
- **Kiểm tra `d->f13.textureCompressionASTC_HDR` + `etc2`:** Probe lúc chạy (`d->f.textureCompressionETC2`), không hardcode GPU.

### 5.2 [3B — P1] Audit `s->raw` trong `d3d_bc.c:716`
- Khi `raw_want(n)` bật, mỗi ảnh BC có thêm **1 buffer bản gốc BC** (`st_raw`) chỉ để phục vụ trường hợp hiếm game `CopyImage(BC → UINT)` hoặc `CopyImage(BC → BC)`.
- *Nâng cấp:* **Đếm `st_raw` trên Elden Ring** + chỉ cấp `s->raw` **khi ảnh có flag `USAGE_TRANSFER_SRC_BIT` VÀ `STAGING`/copyback thực tế**, hoặc đặt `s->raw` vào **CPU file-backed / `MEM_READBACK`**, giải phóng `s->raw` khỏi VRAM nóng nếu sau 2 phút không ai đọc!

### 5.3 [3C — P1] Hiện thực **`cpu.anhxa`** (Clean File-Backed RX Code Cache)
- Thay vì `102 MB` `MAP_ANONYMOUS` (ép đẩy ra swap khi thiếu RAM!), lưu vùng mã `HOT_RX` / `COLD_RX` đã dịch vào tệp cache (`$CACHE/jit-<buildid>-<exe-hash>.bin`), ánh xạ `mmap(NULL, size, PROT_READ | PROT_EXEC, MAP_PRIVATE, fd, 0)`.
- **Lợi kép:** (a) Các trang mã cũ chưa dùng là **clean pages** → Android kernel bỏ tức thì (**0 byte swap, 0 I/O ghi!**), (b) Lần mở game thứ 2 **bỏ hoàn toàn bước dịch lại + giảm nóng lúc loading!**

### 5.4 [3D — P1] Sửa `mem.nguoi` trong `bo_nho.c` — Chạy theo **pha game** thay vì mù giữa map
- Hiện trạng (`SOLUTION-v1` Key Finding #6): `mem.nguoi` **18,5 → 18,3 FPS** (chậm hơn nhẹ) vì luồng nền vẫn thăm dò/đẩy `MADV_PAGEOUT` giữa cảnh gameplay bình thường.
- *Nâng cấp:* Liên kết `dieu_phoi.c` với `bo_nho.c`:
  - **Chỉ bật thăm dò/đẩy trang nguội** khi: `pressure >= 2` **HOẶC** `loading/menu` (FPS thấp / đang tạo nhiều texture mới) **HOẶC** `avail < 1.800 MB`.
  - Khi đứng map ổn định & `avail >= 1.800 MB`: **ngủ hoàn toàn**, 0 fault nhân tạo!

### 5.5 [3E — P1] Thu gọn pool `747 MB` buffer & ngân sách chung `≤ 7 GB`
- Ở `d3d_vk.c:590` (`block_size()`): thêm giới hạn trần `cap = 16 MB` (thay vì `64 MB`) khi `pressure >= 1` để giảm phần đuôi trống trong pool; in thống kê `live_bytes / alloc_bytes` (tỷ lệ dùng thật) mỗi 10 giây để biết ngay pool nào phân mảnh > 25%.

---

## 6. Trụ cột 4 — `engine/dieu_phoi.c` + `nt_thread.c` + `gpu.luong`

1. **[4A — P0] Sửa đúng nguyên nhân của `14,5 ms` mất tích** (theo kết quả Đợt 0 mục 1.3 — **không đoán trước khi đo!**).
2. **[4B — P1] Adaptive Spin → Futex cho `nhip.ngu` (`nt_thread.c`):**
   - `THONG-KE-TOI-UU.md` §3 chỉ ra `nhip.ngu` hiện ngủ hơi sâu (**wake latency 2 µs → 42 µs** với việc nhiều luồng!).
   - *Nâng cấp:* Thay vì ngủ ngay, dùng **3 nấc**: `PAUSE × 64` (~1–2 µs) → `WFE` (nếu có event monitor) hoặc spin ngắn `8–12 µs` → `futex(FUTEX_WAIT_BITSET)`. Khi producer ghi work, **chỉ gọi `FUTEX_WAKE` nếu `atomic_load(waiters) > 0`** (loại 90% syscall futex vô ích!).
3. **[4C — P1] `nhip.deu` 2.0 với `VK_KHR_present_wait2` + `AChoreographer`** (bỏ ngủ CPU).
4. **[4D — P1] `gpu.luong` (Render-recording thread riêng *TRONG CÙNG TIẾN TRÌNH*):**
   - Khác Vortek (tốn IPC socket/shm giữa 2 tiến trình), `gpu.luong` dùng **1 SPSC lock-free ring buffer trong RAM thường** (`~4 MB`), truyền các bản ghi command đã giải mã nhẹ (`draw`, `bind`, `barrier`, `copy`).
   - **Tác dụng trực tiếp:** Giải phóng **3–6 ms ghi lệnh Vulkan** (`vkCmd*` + driver validation nội bộ Mali) ra khỏi luồng chính, đẩy thẳng sang 1 nhân riêng → **CPU luồng chính giảm từ `69 Mcyc` → `~58–62 Mcyc`!**
5. **[4E — P2] ADPF Hint tách nhóm (`main` + top 2–3 `GXWorker`):** Gọi `APerformanceHint_reportActualWorkDuration` riêng cho khung game thay vì trộn cả luồng audio/UI; **không** dùng `uclamp` / `sched_setaffinity` (đã xác nhận bị SELinux chặn trên Vivo V2502A!).

---

## 7. Trụ cột 5 — Vá `suite.log`, `ve-codex`, `xinput1_4`, Validation & Đa SoC

| Mục | Bằng chứng hiện tại | Công việc cụ thể | Tiêu chí đạt |
|---|---|---|---|
| **5A. Hồi quy `suite.log` (03:55)** | `crt arm64`, `chu_32 x64/arm64`, `sys arm64`, `seh arm64` (`__fastfail`), **`proc arm64` (14 lỗi: `LastError 6/87/109/193`)** | Sửa từng lỗi gốc + thêm regression test; **chặn merge optimization nếu `suite` đỏ** | `loi/exe/w32/linux/3d` = **0 SAI** |
| **5B. Merge tồn đọng `ve-codex`** | `WLDAP32` ordinals (245+177), `setlocale/NLS`, `d11` `PIPELINE_STATISTICS`/`SO_STATISTICS`, `snd_clock.c` (`wow_on`) | Review diff + chạy test `d11_32`, `snd`, `crt`, `nls` | Xanh cả x64 & ARM64 |
| **5C. Thật hóa `xinput1_4`** | `docs/do-phu/xinput1_4.md`: **7/7 hàm mới chỉ trả hằng số!** | Nối `XInputGetState/SetState/GetCapabilities/Enable` vào backend tay cầm Android (chung với `pad`/`dinput8`) | Game Xbox controller nhận nút + rung thật |
| **5D. Khronos Validation Layer** | Chưa chạy trọn lượt cho `d9`/`d10`/`d11`/`d12`/`dstorage` | Chạy 1 lượt trên Vivo V2502A, sửa **100% ERROR** (nhất là trước khi bật `LAZILY_ALLOCATED` + `local_read` + `descriptor_buffer`!) | **0 validation ERROR** |
| **5E. Chuẩn hóa `adb -P 5041` & Đa SoC** | Mọi script `android/out/*.sh` + probe Adreno/Mali/Xclipse | Bọc probe runtime 100% cho: `BC`, `ETC2`, `ASTC_LDR/HDR`, `LRCPC3`, `LAZILY_ALLOCATED`, `HOST_CACHED`, `local_read`, `descriptor_buffer`, `AFRC`, `present_wait2`, `queueCount`, `16 KB page`, `VK_KHR_vertex_attribute_divisor` | 0 hardcode tên chip/game |
| **5F. Kiểm tra thêm Game #2 & #3** | Mới test Elden Ring (DX12) | 1 game **DX9 32-bit** (trần 2–3 ngày) + 1 game **Unity DX11 64-bit** (trần 3–5 ngày) để tránh overfit | Quá hạn vẫn kẹt API → dùng **Kế hoạch B** ghép `jit.c`/3-zone/`d3d_bc`/`local_read` về Vigil PC |

---

## 8. INVERSION — 6 giả định sai đã lật ngược

1. **"CPU của 5.0 vẫn yếu hơn Box64 nên cần viết lại."** → *Lật ngược:* **`68–70 Mcyc`** vs **`86–93 Mcyc` Box64** (−22%!). *Chân lý:* Chỉ cần dọn `102 MB` JIT + `14,5 ms` mất tích + ext Mali.
2. **"Bỏ rào `dmb` / bật `STLUR` là đòn bẩy chính."** → *Lật ngược:* Bỏ hết TSO chỉ bớt `14/69 Mcyc` (và game sập); `STLUR` + `LDAPUR` chậm 6–7× trên C1. *Chân lý:* Giữ TSO chuẩn, **cắt `2× DMB ISHLD` ở `gate_light:3284`**, bỏ acquire ở **RO/stack/GVN**, tách cờ `cpu.l3` đọc/ghi.
3. **"`ASTC 4×4` là tối ưu nhất cho mọi BC."** → *Lật ngược:* `d3d_bc.c:699,715` **nhân 2× BC1/BC4/BC5** và **nhân 8× BC6H**! *Chân lý:* **`ETC2` / `EAC_R11` / `EAC_R11G11` / `ASTC_HDR`** giữ đúng tỷ lệ 1:1.
4. **"Tự xoay, nén ảnh, đệm đều nên bật bằng cách ngủ CPU."** → *Lật ngược:* `nhip.deu` ngủ CPU từng làm mất **2,6 FPS (`19,5 → 16,9`)**. *Chân lý:* Dùng **`VK_KHR_present_wait2`** + `preTransform`.
5. **"Chạy `mem.nguoi` liên tục để đỡ OOM và tăng FPS."** → *Lật ngược:* Thực đo **`18,5 → 18,3 FPS`** (hại nhẹ giữa map!). *Chân lý:* Chỉ bật khi **loading/menu/`pressure >= 2`**, ưu tiên **xóa bản thừa & co VRAM gốc**.
6. **"Benchmark trên Xeon + qemu + lavapipe đại diện cho Vivo."** → *Lật ngược:* Cả `SUBOPTIMAL`, nhân luồng con, `mem.thang` (+6,5%), `STLUR` đều ẩn trên PC. *Chân lý:* **Mặc định chỉ chốt bằng A/B `A→B→B→A` cùng `skin °C` trên Vivo thật.**

---

## 9. Fermi Estimation & Bảng ngân sách từng ms / MB

### 9.1 Ngân sách thời gian khung hình (Elden Ring 720p, nóng ~38 °C)
Mốc hiện tại: **`49,0 ms` (`20,4 FPS`)** = `~34,5 ms user main` + **`~14,5 ms` mất tích**. Đích 30 FPS: **`≤ 33,3 ms`**.

| Hạng mục | Thấp (bảo thủ) | Giữa (kỳ vọng) | Cao (tốt nhất) | Ghi chú cơ sở |
|---|---:|---:|---:|---|
| 4A. Cắt `14,5 ms` mất tích (off-CPU/OP_HOLE/swap) | −4,0 ms | −7,5 ms | −10,5 ms | Phụ thuộc kết quả Đợt 0 |
| 1A–1C. Tách 3 vùng JIT (`102→35 MB`) + `RELAYOUT` + `ICALL` | −2,5 ms | −4,5 ms | −6,5 ms | Đánh thẳng `18%` frontend + `RLOOK` 1 MB |
| 1D–1G. `gate_light` + atomic DMB + RO/GVN acquire + `l3` | −0,8 ms | −1,8 ms | −3,2 ms | Giảm `19,4 → ~12 M` acquire & xóa 2 `DMB` |
| 2A–2F. `Type 1/2` + `local_read` + `desc_buf` + `AFRC` + `preRot` | −1,2 ms | −3,0 ms | −4,5 ms | Giảm băng thông DDR → hạ nhiệt +100–200 MHz |
| 4D. `gpu.luong` (ghi `vkCmd*` trên luồng riêng cùng proc) | −1,0 ms | −2,5 ms | −4,0 ms | Rút khỏi luồng chính |
| **Khung còn lại (chưa cần `cpu.nong` T2!)** | **39,5 ms** | **29,7 ms** | **20,3 ms** | |
| **FPS NÓNG DỰ KIẾN** | **25,3 FPS** | **33,7 FPS** | **49,3 FPS** | *(Trần GPU Mali nóng ~35–40 FPS sau `local_read`+`AFRC`)* |

*(Cộng thêm `1H cpu.nong` nếu sau 4D vẫn dưới 30 FPS: thêm `−2 → −5 ms`.)*

### 9.2 Ngân sách bộ nhớ (`~9,5 GB → ≤ 6,8–7,2 GB`)
| Mục | Hiện tại (`PLAN-v1`) | Sau nâng cấp | Tiết kiệm |
|---|---:|---:|---:|
| Game tự xin (committed) | ~3.400 MB *(trên 6.060 reserved)* | ~3.400 MB | 0 *(game sở hữu)* |
| Ảnh đồ hoạ (`d3d_bc.c`) | 1.284 MB | ~650–900 MB (`ETC2`/`EAC`/`ASTC_HDR`) | **−380 → −630 MB** |
| Transient attachments (`Type 2 LAZY`) | (nằm trong ảnh/VRAM) | SRAM trên tile | **−100 → −250 MB** |
| Buffer (`747 MB`) + Upload (`184 MB`) | 931 MB | ~650–780 MB (`cap=16MB`, audit `s->raw`) | **−150 → −280 MB** |
| Mã dịch JIT (`102 MB` ẩn danh) | 102 MB | **~30–35 MB clean file-backed** | **−67 MB (0 swap!)** |
| **TỔNG (`RAM + swap`)** | **~9,5 GB** *(4,6+4,9)* | **~6,5–7,3 GB** *(~3,8+2,7–3,5)* | **−2,2 → −3,0 GB!** |

---

## 10. RICE Scoring, Quadrant, Lộ trình 4 Đợt & Stop Gates

`RICE = (Reach × Impact × Confidence) ÷ Effort (ngày làm việc)`.

| Hạng | Mã | Việc cụ thể | R | I | C | E | RICE | Giao cho | Stop Gate / Điều kiện đạt |
|---|---|---|---|---|---|---|---|---|---|
| **1** | **1D** | `jit.c:3284`: Đổi `2× DMB ISHLD` → `NOP; NOP` | 10 | 2 | 95% | 0,1 | **190,0** | Claude | 0 lỗi `tso_thu`, exit API nhanh hơn |
| **2** | **4A** | Đo Đợt 0 giải **14,5 ms mất tích** + microbench `STLUR Q` | 10 | 5 | 95% | 0,5 | **95,0** | Claude | Đủ tổng `49 ± 2 ms` + kết luận `cpu.l3` |
| **3** | **2A/2B** | `d3d_vk.c:580-590`: Mở `Type 2 LAZY` + ưu tiên `Type 1 CACHED` + flush | 10 | 4 | 85% | 1,0 | **34,0** | Claude | `mem.thang` hết bị `+6,5%`, VRAM giảm |
| **4** | **5A/B/D** | Fix `suite.log` + merge `ve-codex` + Khronos Validation | 10 | 3 | 95% | 1,5 | **19,0** | Claude + Codex | `suite` xanh 100%, 0 validation ERROR |
| **5** | **3A** | `d3d_bc.c`: **`BC1→ETC2`, `BC4→EAC_R11`, `BC5→EAC_RG11`, `BC6H→ASTC_HDR`** | 9 | 4 | 85% | 2,0 | **15,3** | Codex | PSNR kiểm chứng + tiết kiệm ≥ 300 MB |
| **6** | **1A** | `jit.c`: **Tách 3 vùng `HOT_RX` / `COLD_RX` / `META_RW`** (`102→≤35 MB`) | 10 | 5 | 85% | 3,0 | **14,2** | Claude | `frontend-membound` `18% → ≤ 11–13%` |
| **7** | **2C–2F** | Bật `local_read` + `desc_buf` (no `VAR_CNT`) + `AFRC` + `preRot` + `present_wait2` | 9 | 5 | 75% | 3,5 | **9,6** | Claude | `GPU ms` & `load+store`/khung giảm rõ |
| **8** | **1B/1C/1F** | `RELAYOUT` (`main+workers`) + `ICALL` 2-slot + `RLOOK` 32K + RO/stack acquire trim | 10 | 4 | 80% | 3,5 | **9,1** | Claude | `main Mcyc ≤ 60`, `acquire` −25% |
| **9** | **3B–3E** | `cpu.anhxa` + `mem.nguoi` theo pha + audit `s->raw` + `block cap 16 MB` | 9 | 3 | 75% | 3,0 | **6,8** | Codex | `RAM+swap ≤ 7,5 GB`, 0 swap code cache |
| **10** | **2G/5C** | Cắt `OP_HOLE` + thu hẹp barrier `help_run` + thật hóa `xinput1_4` (7/7) | 9 | 4 | 75% | 4,0 | **6,8** | Claude + Codex | 0 `vkWaitSemaphores` giữa khung; tay cầm chạy |
| **11** | **4B/4D** | `gpu.luong` (cùng proc) + adaptive spin→futex + ADPF split | 9 | 4 | 65% | 4,5 | **5,2** | Claude | Main giảm thêm ≥ 3 ms/khung |
| **12** | **1H/2H** | `cpu.nong` (Tier-2 thin IR) + `queue[1]` async upload | 9 | 5 | 50% | 12,0 | **1,9** | Claude | Cổng: thử tay 20 vùng ≥ 6% |

### Quadrant: Impact vs Effort

```
                           HIGH IMPACT
                                ▲
     ┌──────────────────────────┼──────────────────────────┐
     │  1H/2H cpu.nong/queue[1] │  4A Đo 14,5 ms ★         │
     │  4D gpu.luong            │  2A/2B Type 1/2 d3d_vk ★ │
     │  2G OP_HOLE compute      │  1A Tách 3 vùng JIT ★    │
HIGH │                          │  3A ETC2/EAC/ASTC_HDR ★  │ LOW
EFF  │                          │  2C-2F local_read/AFRC ★ │ EFF
     │                          │  1B/C/F RELAYOUT+ICALL   │
     ├──────────────────────────┼──────────────────────────┤
     │  3C cpu.anhxa            │  1D gate_light NOP;NOP ★ │
     │  5C xinput1_4            │  5A/B/D Fix suite+val. ★ │
     └──────────────────────────┴──────────────────────────┘
                                ▼
                           LOW IMPACT
```

### Lộ trình 4 Đợt

```
Đợt 0 (Ngày 1)         Đợt 1 (Ngày 2–5)           Đợt 2 (Ngày 6–10)          Đợt 3 (Ngày 11–18+)
┌──────────────────┐   ┌──────────────────────┐   ┌──────────────────────┐   ┌──────────────────────┐
│ 1D gate_light    │──►│ 2A/2B Type 1/2 d3d_vk│──►│ 2C-2F local_read/    │──►│ 2G OP_HOLE + 5C xin  │
│ 4A Off-CPU trace │   │ 5A/B/D suite + val.  │   │   desc_buf/AFRC/wait2│   │ 4B/4D gpu.luong/ADPF │
│   + vec STLUR    │   │ 3A ETC2/EAC/ASTC_HDR │   │ 1B/C/F RELAYOUT/ICALL│   │ 1H/2H (nếu <30 FPS)  │
└──────────────────┘   │ 1A Tách 3 vùng JIT   │   │ 3B-3E anhxa + pool   │   │ + Game #2 & Game #3  │
                       └──────────────────────┘   └──────────────────────┘   └──────────────────────┘
Cổng 0: Đủ 49 ms       Cổng 1: ≤35 MB JIT,        Cổng 2: 26–30 FPS nóng,    Cổng 3: ≥30 FPS nóng,
& policy STLUR Q       ≤7,5 GB RAM, 0 val err     load/store DDR giảm ≥30%   30 phút 0 crash, 3 game
```

---

## 11. Quy tắc đo A/B, Rollback & Edge Cases

1. **Mọi công tắc mới trong `engine/toi_uu.h`:** `cpu.tach3`, `cpu.relayout`, `cpu.icall`, `cpu.ro_acq`, `gpu.lazy`, `gpu.localread`, `gpu.descbuf`, `gpu.afrc`, `gpu.prerot`, `gpu.etc2` — mặc định **TẮT** cho tới khi đạt **2 cặp liên tiếp A→B→B→A** cùng nhiệt độ vỏ (`±0,5 °C`) trên Vivo V2502A.
2. **Rollback tức thì:** `VIGIL_OPT="cpu.tach3=0;gpu.localread=0;..."` hoặc `VIGIL_OPT=tat`.
3. **Edge cases bắt buộc kiểm:**
   - `cpu.tach3`: `jit_drop()` phải đồng bộ xóa entry trong `RLOOK`, `ICALL` slot và `HOT/COLD` mà không reuse khi còn luồng ở epoch cũ.
   - `cpu.ro_acq`: phải hook `VirtualProtect` / `munmap` / `jit_drop` — nếu trang đổi từ `PROT_READ` → `RW`, lập tức invalid block!
   - `2A LAZILY_ALLOCATED`: fallback tự động sang `MEM_GPU` thường nếu game đột ngột copy/sample depth hoặc color đó.
   - `2D descriptor_buffer`: **luôn tắt `VARIABLE_DESCRIPTOR_COUNT`** khi phát hiện Mali / quirk.
   - `3A ETC2/EAC`: giữ `VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT` compatibility map; nếu ảnh là `typeless` dùng 2 view khác loại, fallback sang `ASTC`/`RGBA8`.
   - `2C local_read`: nếu pass A và B khác `renderArea`/`sampleCount`, hoặc có compute UAV chen giữa → ngắt pass an toàn.

---

## 12. Mô hình Feynman, UC5 Multi-Viewpoint & Maturity Ladder

- **Feynman (12-year-old analogy):** Nhà máy 5.0 **tự làm nhanh hơn nhà máy đối thủ (Box64) 22%**. Thế nhưng: (1) nó **để lẫn thùng hàng, hóa đơn và phế liệu ngay giữa băng chuyền** (`Block 64B` + `cold` + `literal` → `102 MB`), (2) **bắt nhân viên tự khuân đồ qua bãi cát lún** (`Type 0` uncached VRAM) và **chèn 2 đèn đỏ giả ở cửa kho** (`gate_light` 2× `DMB ISHLD`!), (3) **đóng gói hộp 4 kg vào thùng 8 kg** (`BC1/BC4 → ASTC 4×4`), và (4) **nghỉ 14,5 ms giữa mỗi lô mà chưa bấm giờ xem đang đợi ai**. Dọn sạch 4 thứ đó là tự vượt 30 FPS!

### UC5 Multi-Viewpoint Table
| Góc nhìn | Mối quan tâm | Kết luận |
|---|---|---|
| **Kiến trúc sư JIT** | Độ sạch `jit.c`, tránh sa lầy Tier-2 quá sớm | Làm `1A–1F` trước; giữ `1H cpu.nong` sau cổng 6% |
| **Đồ hoạ / Mali** | Băng thông DDR + nhiệt + UB validation | `2A/2B` + `2C local_read` + `2D desc_buf` + `5D validation` là đòn lớn nhất |
| **Người chơi** | Ổn định ≥ 30 FPS, không OOM, tay cầm, hình đẹp | `3A ETC2/EAC` (tùy chọn), `2F wait2`, `5C xinput1_4` |
| **QA / Đa SoC** | Regressions `suite.log`, Adreno/Xclipse chưa test | Khóa `#4` xanh 100%, 100% probe runtime |

**Tổng hợp:** Không có lý do gì phải bỏ nền 5.0 hay viết lại nữa — chỉ cần thực thi kỷ luật Đợt 0 → 2 để đổi ưu thế `69 Mcyc` thành `30+ FPS` nóng và `≤ 7 GB` RAM thật.

### Maturity Ladder
- *Startup (hiện tại — 1 máy, 1 game nặng):* Vá `suite`, giải 14,5 ms, co `102→35 MB`, bật Mali ext, `ETC2/EAC`.
- *Scale-up (3–10 game DX9/11/12, 3 SoC):* Kiểm Adreno/Turnip & Xclipse, hoàn thiện `xinput1_4`/`d3dcompiler_47`/`WLDAP32`/`NLS`/`cpu.x87`.
- *Enterprise (phát hành rộng):* `cpu.anhxa` cache versioning tự động, telemetry crash/hang, nhạc trưởng `nhip.tuchon` tự tối ưu theo hồ sơ từng thiết bị.

---

## 13. Sơ đồ tổng hợp (UC1)

```
     ╔═══════════ VIGIL ENGINE 5.x MAX (_gemini): 20 → 30–36 FPS NÓNG ═══════════╗
     ║  Nền sẵn có: 69 Mcyc main (−22% vs Box64!) | 100% tự viết | 7 min 0 OOM   ║
     ╚══════════════════════════════════╤════════════════════════════════════════╝
                                        │
   ┌──────────────────┬─────────────────┼─────────────────┬──────────────────┐
   ▼                  ▼                 ▼                 ▼                  ▼
[1. ĐO 4A+1D]     [2. JIT.C 2.0]     [3. MALI/VK]     [4. MEM/BC]       [5. ĐỘ ĐÚNG]
• Giải 14,5 ms    • 1A 3-Zone Pool   • 2A Type2 LAZY  • 3A BC1→ETC2     • 5A Fix suite
• vec STLUR bench   (102→≤35 MB!)    • 2B Type1 CACH  •    BC4→EAC_R11  • 5B ve-codex
• Xóa 2 DMB thừa  • 1B RELAYOUT      • 2C local_read  •    BC5→EAC_RG11 • 5C xinput1_4
  ở gate_light      main+workers     • 2D desc_buf    •    BC6→ASTC_HDR • 5D Khronos
  (jit.c:3284)    • 1C ICALL 2-slot    (no VAR_CNT!)  • 3B Audit s->raw    0 ERROR
                  • 1E/1F Atom/RO    • 2E/F AFRC+wait • 3C cpu.anhxa    • 5E 100% probe
                  • 1H cpu.nong (T2) • 2G Cut OP_HOLE • 3D/E pha/16MB      đa SoC
   └──────────────────┴─────────────────┼─────────────────┴──────────────────┘
                                        ▼
              ┌──────────────────────────────────────────────────┐
              │  VÒNG LẶP PHẢN HỒI DƯƠNG (DDR & NHIỆT)           │
              │  • RAM+swap: 9,5 GB → 6,5–7,3 GB                 │
              │  • Khung nóng: 49 ms → 29,7 ms (~33,7 FPS!)      │
              │  • Mát hơn → xung CPU/GPU tự tăng +100–200 MHz   │
              └─────────────────────────┬────────────────────────┘
                                        ▼
              ┌──────────────────────────────────────────────────┐
              │  ĐO A/B (A→B→B→A, skin °C) + GAME #2/#3          │
              │  (Quá hạn 3–5 ngày → Kế hoạch B ghép về VigilPC) │
              └──────────────────────────────────────────────────┘
```

---

## 14. Sources, Lineage & Token Summary

### Source 1: Local (`D:\Vivo\Vigil-Engine` @ `1b3dd8d`)
- [SOLUTION-v1-vigil-engine-ra-lai-thiet-ke.md](file:///D:/Vivo/Vigil-Engine/docs/SOLUTION-v1-vigil-engine-ra-lai-thiet-ke.md)
- [PLAN-v1-qua-dem-fps-ram.md](file:///D:/Vivo/Vigil-Engine/docs/PLAN-v1-qua-dem-fps-ram.md)
- [THONG-KE-TOI-UU.md](file:///D:/Vivo/Vigil-Engine/docs/THONG-KE-TOI-UU.md)
- [BO-SUNG-v1-VigilEngine-Gap-Audit.md](file:///D:/Vivo/Vigil-Engine/docs/BO-SUNG-v1-VigilEngine-Gap-Audit.md)
- [jit.c](file:///D:/Vivo/Vigil-Engine/engine/jit.c#L97-L110), [jit.c:365-420](file:///D:/Vivo/Vigil-Engine/engine/jit.c#L365-L420), [jit.c:495-555](file:///D:/Vivo/Vigil-Engine/engine/jit.c#L495-L555), [jit.c:550-680](file:///D:/Vivo/Vigil-Engine/engine/jit.c#L550-L680), [jit.c:3240-3375](file:///D:/Vivo/Vigil-Engine/engine/jit.c#L3240-L3375)
- [d3d_vk.c:125-175](file:///D:/Vivo/Vigil-Engine/engine/d3d_vk.c#L125-L175), [d3d_vk.c:575-620](file:///D:/Vivo/Vigil-Engine/engine/d3d_vk.c#L575-L620)
- [d3d_bc.c:680-752](file:///D:/Vivo/Vigil-Engine/engine/d3d_bc.c#L680-L752)
- [nt_d3d12.c:1165-1235](file:///D:/Vivo/Vigil-Engine/engine/nt_d3d12.c#L1165-L1235)
- [bo_nho.c:1-120](file:///D:/Vivo/Vigil-Engine/engine/bo_nho.c#L1-L120), [toi_uu.h](file:///D:/Vivo/Vigil-Engine/engine/toi_uu.h)
- [suite.log](file:///D:/Vivo/Vigil-Engine/android/out/suite.log), [dl.sh](file:///D:/Vivo/Vigil-Engine/android/out/dl.sh), [vk.json](file:///D:/Vivo/Vigil-Engine/android/out/vk.json)

### Source 2: External (Citation Mandate — đủ 4 loại)
| Loại | Nguồn | Relevance |
|---|---|---|
| **Quote** | > "We should forget about small efficiencies, say about 97% of the time... Yet we should not pass up our opportunities in that critical 3%." — Donald Knuth (1974), *ACM Computing Surveys* | Tập trung vào 5 đòn bẩy lớn thay vì vi tối ưu 1% |
| **Paper** | *Arancini: A Hybrid Binary Translator for Weak Memory Model Architectures* (ASPLOS 2026) | Tham chiếu cho TSO tối thiểu & Tier-2 IR mỏng |
| **Tech Blog** | [Arm: Mobile Vulkan Best Practices](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/vulkan-mobile-best-practices-and-management) & [Vulkan Samples: Command Buffer Usage](https://docs.vulkan.org/samples/latest/samples/performance/command_buffer_usage/README.html) | `LAZILY_ALLOCATED`, `local_read`, `AFRC`, pre-rotation |
| **Case Study** | [Meta BOLT (2018)](https://engineering.fb.com/2018/06/19/data-infrastructure/accelerate-large-scale-applications-with-bolt/) `[DATED]` (+7% HHVM) & [Factorio FFF #446](https://factorio.com/blog/post/fff-446) (+11–35% native vs JIT) | Cơ sở định lượng cho `HOT/COLD/META` + `RELAYOUT` |

### Document Lineage
| Version | Document | Focus | Status |
|---|---|---|---|
| v1 | `BO-SUNG-v1-VigilEngine-Gap-Audit.md` | Audit lỗi/API ban đầu | Nền tảng |
| v1 | `SOLUTION-v1-vigil-engine-ra-lai-thiet-ke.md` | Kết quả đêm 24→25/12 | Nền số đo |
| v1 | `UPGRADE-v1-VigilEngine-5.x-Max.md` | Bản tổng hợp ngắn | Superseded |
| **v1** | **`UPGRADE-v1-VigilEngine-5.x-Max_gemini.md`** | **Đặc tả chi tiết tới dòng code, struct diff, script đo Đợt 0, RICE & cổng kiểm** | **Hiện hành** |

### Token Summary
```
Files scanned:    16 local sources (docs, logs, C line ranges) | ~62,000 tokens
External queries: 0 (verified citations reused)
Output:           ~9,200 tokens
TOTAL:            ~71,200 tokens
Context usage:    ~36% of 200K window
Budget status:    OK
```
