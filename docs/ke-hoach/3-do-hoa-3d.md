# Chương 3: Đồ họa 3D, từ Direct3D xuống GPU của điện thoại

Chương này gồm mọi thứ nằm giữa lời gọi đồ họa của chương trình Windows và GPU: `vulkan-1.dll`, DXVK, VKD3D-Proton, DXGI, D3DKMT, OpenGL, DirectDraw, Direct2D, DirectWrite, DirectComposition, đường đưa ảnh lên màn hình, biên dịch shader, bộ nhớ GPU và cách thử.
Ý chính: `vulkan-1.dll` là DLL tích hợp chạy thẳng trên ARM64 và gọi driver ngay trong tiến trình game. DXVK và VKD3D-Proton là DLL Windows x64 nguyên bản, được dịch như mã game. Vì không còn tiến trình đồ họa thứ hai, toàn bộ phần đóng gói, vòng đệm và giải mã lệnh Vulkan của Vigil PC biến mất.
Thứ tự làm: Vulkan đi thẳng và một mẫu D3D11 đúng hình (M2), rồi bù phần driver thiếu và bộ trình riêng cho game D3D9 tới D3D11 (M3), rồi VKD3D-Proton (M4), rồi hai phần bù nặng cho Elden Ring (M5), rồi tốc độ GPU (M6), cuối cùng là bề rộng: 32 bit, OpenGL, Direct2D, DirectDraw (M7).
Rủi ro lớn nhất thứ nhất: driver Mali đã đo thiếu ghi bộ nhớ từ vertex shader và thiếu tài nguyên chia ô, nên D3D12 mức 12_0 mà Elden Ring xin không có thật trên phần cứng (D3-32, D3-33).
Rủi ro thứ hai: VKD3D-Proton 3.2 nguyên bản từ chối tạo thiết bị trên driver đó vì hai điều kiện nữa (D3-25). Có thể phải giữ một bản vá nhỏ, và việc đó cần chủ dự án quyết.
Rủi ro thứ ba: mới có số đo của một máy, một GPU. Mọi điều về Adreno, Xclipse, PowerVR trong chương này là "chưa kiểm" trừ khi ghi khác.

## Nền đã kiểm trước khi viết

| Điều đã kiểm | Kết quả | Kiểm ở đâu |
|---|---|---|
| Yêu cầu của VKD3D-Proton 3.2.0 (bản nguồn `16ff748`) | Xem bảng tính năng bên dưới | Mã nguồn: `libs/vkd3d/device.c` hàm `vkd3d_init_device_caps` và `d3d12_device_caps_init_feature_level`, README mục Drivers, tệp `VP_D3D12_VKD3D_PROTON_profile.json` |
| Yêu cầu của DXVK 2.7.1 | Vulkan 1.3, `VK_KHR_maintenance5`, tổng cộng 41 mục buộc | Bảng đối chiếu từ `dxvk_device_info.cpp` trong `r11/tools/dxvk27/README.md`; trang "DXVK 2.7 released" của GamingOnLinux nói cùng ý về maintenance5 |
| Yêu cầu của DXVK 3.x | Vulkan 1.4, `depth_clip_enable`, `maintenance5`, `maintenance6`, `load_store_op_none`, `robustness2`, `transform_feedback`, 256 byte push constant, số nguyên 8, 16, 64 bit, `scalarBlockLayout`. Trang ghi rõ không hỗ trợ chính thức driver di động | Wiki DXVK, trang "Driver support"; ghi chú bản 3.0 trên newreleases.io |
| Driver máy đo (Mali-G1-Ultra, Vulkan 1.3.305) | Cột "Máy đo" của bảng tính năng | `r11/tools/dxvk27/README.md`, `r11/tools/vkd3d32/README.md` |
| Hàm Windows mà DXVK 2.7.1 và VKD3D-Proton 3.2 nhập mà engine chưa có | Rất ít, liệt kê ở D3-07 và D3-28 | Đọc bảng nhập của chính các DLL đang đóng gói trong Vigil PC rồi so với `docs/do-phu` |

Hệ quả: máy Vulkan 1.3 như máy đo dùng DXVK 2.7.1, không dùng được 3.x. Bản DXVK phải chọn theo khả năng driver, không ghim một bản cho mọi máy.

## Prism trong Vigil PC: dời gì, bỏ gì

Prism là phần đồ họa phía Android của Vigil PC (`r11/app/src/main/cpp/vortekrenderer`). Mã này có gốc ngoài, nên với mỗi tệp dời sang phải ghi rõ nguồn và giấy phép; phần nào không rõ thì viết lại theo ý tưởng.

| Phần của Prism | Quyết định | Vào việc |
|---|---|---|
| Vòng đệm lệnh, `request_handler.c`, `vortek_serializer.h`, bảng mã yêu cầu, nhật ký descriptor | Bỏ hẳn. Không còn hai tiến trình | D3-01, D3-26 |
| Bộ giải nén BC và chuyển ASTC bằng compute (`texture_decoder.c`, `astc_compute.inc`, `r4_astc.comp`, `bc_decoder.h`) | Dời. Đổi cách gọi: ghi thẳng vào command buffer của game thay cho hàng đợi tải riêng | D3-10 |
| Bù clip và cull distance, đổi định dạng scaled, gỡ PointSize (`vigil_clip.h`, `shader_inspector.c`) | Dời ý tưởng và bài thử, viết lại bằng một bộ đọc SPIR-V gọn | D3-11 |
| Gộp lượt vẽ và nới rào chắn (`render_plan.inc`, `vigil_render.h`) | Dời thuật toán. Nay phải tự ghi lại command buffer vì không còn gói lệnh sẵn | D3-36 |
| Gộp lần nộp (`submit_batch.inc`, `ordered_submit.inc`) | Dời luật gộp và bài thử | D3-29 |
| Cache pipeline trên đĩa (`r5_cache.inc`) và nhóm luồng biên dịch (`async_pipeline_manager.c`) | Dời định dạng tệp và cách ghi an toàn. Nhóm luồng bỏ, vì DXVK và VKD3D đã có luồng biên dịch của chúng | D3-21, D3-34 |
| Cấp vùng nhớ bằng `/dev/dma_heap/system-uncached` rồi chia sẻ fd | Bỏ. Driver tự cấp và tự ánh xạ trong cùng tiến trình. Giữ làm đường lùi cho 32 bit | D3-04, D3-39 |
| Cửa sổ bằng AHardwareBuffer và nhịp trình (`xwindow_swapchain.c`, `vigil_pacing.h`) | Dời ý tưởng, viết lại trên ASurfaceControl | D3-18, D3-19 |
| Hạn mức bộ nhớ (`vigil_memory.h`, `vigil_large.h`) | Dời cách đếm và cách giữ chỗ trước khi cấp | D3-23 |
| Báo có những tính năng driver không có (`checkDeviceFeatures`) | Bỏ cách làm đó. Thay bằng hồ sơ khả năng, mỗi tính năng bù phải có bài thử | D3-06 |
| `libadrenotools` và gói Turnip | Giữ, là thư viện ngoài | D3-12 |

## Bảng tính năng Vulkan: ai cần, máy đo có không, thiếu thì làm gì

"DXVK" là 2.7.1, "VKD3D" là 3.2.0, cả hai đã đối chiếu mã nguồn. "Buộc" là thiếu thì không tạo được thiết bị. "Máy đo" là Mali-G1-Ultra, driver 1.3.305; "?" là chưa có số.

| Tính năng hoặc phần mở rộng | Ai cần | Máy đo | Khi driver thiếu | Việc |
|---|---|---|---|---|
| Vulkan 1.3 | DXVK, VKD3D buộc | Có | Driver 1.1 hoặc 1.2: DXVK 1.10.3 (cần 1.1). D3D12: báo không hỗ trợ | D3-07, D3-24 |
| `maintenance5` | DXVK, VKD3D buộc | Có | Dùng DXVK 2.4.1 cho D3D11. D3D12: không chạy | D3-07 |
| `maintenance6` | VKD3D buộc, DXVK 3.x buộc | Có | Viết phần bù trong `vulkan-1.dll` nếu nhiều máy thiếu, chưa kiểm bao nhiêu máy | D3-27 |
| `robustness2`: `robustBufferAccess2`, `nullDescriptor` | DXVK, VKD3D buộc | Có | `nullDescriptor`: thay bằng tài nguyên rỗng toàn số 0. `robustBufferAccess2`: kẹp chỉ số trong SPIR-V | D3-27 |
| `robustImageAccess2` | VKD3D buộc | Có | Kẹp tọa độ trong SPIR-V khi đọc bằng fetch | D3-27 |
| `push_descriptor` | VKD3D buộc | Có, tối đa 32 | Cấp descriptor set tạm từ vòng nhớ mỗi khung | D3-27 |
| `shaderDrawParameters`, `samplerMirrorClampToEdge` | DXVK, VKD3D buộc | Có | Không bù, báo máy không đủ | D3-06 |
| `transform_feedback` có truy vấn | VKD3D buộc, D3D10 và D3D11 cần | Có, thiếu `geometryStreams` | Vertex bằng compute ghi ra bộ đệm | D3-32 |
| Divisor: tỷ lệ và tỷ lệ 0 | VKD3D buộc, DXVK dùng khi có | Có tỷ lệ, thiếu tỷ lệ 0 và thiếu instance đầu khác 0 | Dời địa chỉ bộ đệm, bước 0 | D3-25 |
| Texel buffer lệch từng phần tử | VKD3D buộc | Uniform có. Storage phải chẵn 64 byte | Xem D3-25, chưa có cách trọn vẹn với bản nguyên | D3-25 |
| Descriptor indexing, từ 1.000.000 descriptor mỗi tầng | VKD3D buộc | Có, 8.388.608 | D3D12: không chạy | D3-26 |
| `mutable_descriptor_type` | VKD3D nên có | ? | VKD3D tự dùng nhiều set riêng, tốn nhớ hơn | D3-26 |
| `descriptor_buffer` | VKD3D, DXVK nên có | Driver có nhưng texel buffer đọc sai 20 trên 20 lần [đo] | Tắt theo bài thử lúc mở máy, dùng set thường | D3-26 |
| `descriptor_heap` | VKD3D 3.2 và DXVK 3.0 ưu tiên | Không | Tự lùi về buffer hoặc set | D3-26 |
| `textureCompressionBC` | DXVK buộc, VKD3D cần | Không | Chuyển ASTC, R8, RG8, RGBA16F bằng compute | D3-10 |
| `shaderClipDistance`, `shaderCullDistance` | DXVK buộc, VKD3D cần | Không | Vá SPIR-V, bỏ điểm ảnh trong fragment shader | D3-11 |
| `depth_clip_enable` | DXVK 3.x buộc, VKD3D cần | ? | Bật `depthClamp` kèm bỏ điểm ảnh ngoài khoảng sâu | D3-11 |
| `fillModeNonSolid` (vẽ khung dây, vẽ điểm) | DXVK buộc | Không | Đổi danh sách tam giác thành danh sách đoạn | D3-11 |
| `wideLines` | VKD3D dùng khi có | ? | Đoạn rộng 1 điểm, ghi vào báo cáo | D3-27 |
| `geometryShader` | DXVK buộc, VKD3D cần | Có | Vertex và geometry bằng compute | D3-32 |
| `tessellationShader` | D3D11 mức 11_0 cần | Có | Chỉ báo mức 10_1, sau này bù bằng compute | D3-32 |
| `vertexPipelineStoresAndAtomics` | D3D mức 11_1 cần | Không | Vertex bằng compute cho đúng pipeline có dùng | D3-32 |
| `logicOp` | Mức 11_1 cần | Có | Đọc lại màu trong fragment shader hoặc chép ảnh | D3-27 |
| `dualSrcBlend` | DXVK buộc, VKD3D cần | Có | Trộn màu bằng đọc ngược trong tile | D3-27 |
| `multiViewport`, `independentBlend`, `imageCubeArray`, `sampleRateShading`, `depthClamp`, `depthBiasClamp`, `occlusionQueryPrecise`, `shaderImageGatherExtended`, `multiDrawIndirect`, `fullDrawIndexUint32` | DXVK buộc | Có | Không bù riêng lúc đầu. Máy thiếu thì dùng DXVK 1.10.3 hoặc báo không đủ | D3-06 |
| `shaderInt64` | DXVK buộc, SM 6.6 cần | Có | Tách thành hai số 32 bit trong SPIR-V | D3-27 |
| `shaderInt16`, `shaderFloat16`, 8 bit | VKD3D cần `shaderInt16` cho SM 6.0, DXVK 3.x cần đủ | `shaderInt16` có, còn lại ? | Nới lên 32 bit nếu không ở trong bộ đệm, còn lại báo mức shader thấp hơn | D3-27 |
| Atomic 64 bit trên bộ đệm và ảnh | SM 6.6, Nanite và loại tương tự | ? | Báo không có. Không bù, vì bù bằng khóa sẽ sai thứ tự | D3-06 |
| Subgroup từ 4, đủ sáu nhóm phép, ở compute và fragment | SM 6.0 trở lên | Có, rộng 16 | Báo mức shader 5.1 | D3-24 |
| Cỡ subgroup chọn được | SM 6.6 `WaveSize` | ? | VKD3D báo lỗi đúng khi shader đòi cỡ không có | D3-24 |
| Sparse 2D, đọc ô trống ra 0, `shaderResourceResidency`, `shaderResourceMinLod`, `filterMinmax` | Mức 12_0 cần, D3D11.2 chia ô | Không | Lớp chia ô bằng phần mềm | D3-33 |
| `conditional_rendering` | D3D12 predication, DXVK dùng khi có | ? | VKD3D và DXVK có đường riêng bằng compute, phải thử | D3-27 |
| `custom_border_color` | VKD3D cần cho màu viền bất kỳ | ? | Chọn màu viền sẵn gần nhất, ghi báo cáo; sau vá shader | D3-27 |
| `D24_UNORM_S8` | D3D9 tới 12 | ? | Dùng `D32_SFLOAT_S8`. Bản lõi DXVK và VKD3D tự làm, phải thử so chiều sâu | D3-27 |
| `extended_dynamic_state3`, `graphics_pipeline_library` | Bớt giật, không buộc | Thư viện pipeline có, nhưng chế độ tương thích của Vigil PC phải tắt | Biên dịch trọn pipeline, hâm nóng | D3-34 |
| `pipeline_library` | DXVK buộc | Có | DXVK 1.10.3 (bản 2.4.1 chưa kiểm có đòi hay không) | D3-07 |
| `dynamic_rendering`, `synchronization2`, `timelineSemaphore`, `bufferDeviceAddress`, `vulkanMemoryModel`, `hostQueryReset`, `maintenance4` | DXVK, VKD3D buộc | Có | Không bù, dùng DXVK 1.10.3 nếu là D3D11 | D3-07 |
| `dynamic_rendering_unused_attachments` | VKD3D cảnh báo khi thiếu | Có | Tạo pipeline theo đúng bộ ảnh đích | D3-27 |
| `fragment_shading_rate`, `conservative_rasterization`, `fragment_shader_interlock` | Mức 12_1, 12_2, tùy game | Có conservative, thiếu interlock | Báo không có | D3-06 |
| Dò tia (pipeline), mesh shader | Mức 12_2 | Không | Báo không có. Không bù | D3-06 |
| `map_memory_placed`, `external_memory_host` | 32 bit, địa chỉ cao | Có `external_memory_host` | Xem D3-04, D3-39 | D3-04 |
| `present_id`, `present_wait` | DXVK, VKD3D ghìm độ trễ | Tên có, chưa kiểm trên cửa sổ Android | Bộ trình riêng tự cấp | D3-18 |

## Nhóm A: cửa Vulkan và mẫu D3D11 đầu tiên

### D3-01 · vulkan-1.dll nối thẳng xuống driver
Mốc: M2 | Cỡ: L | Mức: bắt buộc | Cần trước: CPU-01, AND-01
- **Vì sao:** DXVK, VKD3D-Proton và game Vulkan thuần đều vào GPU qua DLL này. Nó cũng là chỗ thay cho toàn bộ đường truyền lệnh giữa hai tiến trình của Vigil PC.
- **Làm:**
  - Viết `tools/vkgen.py` đọc `vk.xml` đã ghim một phiên bản (tệp của Khronos, ghi giấy phép vào kho), sinh `engine/vk_gen.c`: mỗi lệnh có tên, phần mở rộng sở hữu, bí danh, cấp instance hay device, và kiểu từng tham số.
  - Mỗi hàm sinh ra lấy tham số theo quy ước Win64 rồi gọi con trỏ hàm của driver theo AAPCS64. Tham số thứ i dưới 4 nằm ở RCX, RDX, R8, R9 hoặc XMM cùng thứ tự; từ thứ 5 nằm trên ngăn xếp. Số thực phải đọc theo **vị trí**, khác ARM64 đếm số thực riêng. Kiểu 32 bit phải cắt phần rác ở nửa cao.
  - Struct dùng chung nguyên vùng nhớ: Vulkan chỉ dùng kiểu cỡ cố định, con trỏ và `size_t`, nên bố cục x64 và ARM64 là một. Bộ sinh kèm một tệp `_Static_assert(offsetof)` cho mọi struct, dịch bằng cả hai trình biên dịch để chứng minh, không tin lời.
  - Mở driver bằng `dlopen("libvulkan.so")` trên Android, `libvulkan.so.1` trên Linux, lấy hàm qua `vkGetInstanceProcAddr`. Trên máy chủ dùng driver phần mềm để `make test` có Vulkan mà không cần điện thoại.
  - Đăng ký DLL `vulkan-1` vào `pe.c` (bảng `builtin_name`), xuất đủ tên lõi như loader Windows, kể cả khi chương trình gọi `LoadLibrary` rồi `GetProcAddress`.
- **Đạt khi:** `guest/vkinfo.exe` in cùng nội dung với chương trình C chạy thẳng trên cùng máy, chỉ khác các dòng có trong danh sách cho phép; `guest/vktri.exe` vẽ tam giác ra ảnh ẩn, giống bản C từng điểm ảnh.
- **Lùi:** hàm có kiểu tham số lạ thì bộ sinh dừng và in tên, không đoán.

### D3-02 · Con trỏ hàm, handle, callback và chuỗi pNext
Mốc: M2 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-01
- **Vì sao:** DXVK lấy mọi hàm qua `vkGet*ProcAddr`. Nếu trả thẳng con trỏ ARM64 thì mã x86 nhảy vào mã lạ và chết.
- **Làm:**
  - `vkGetInstanceProcAddr` và `vkGetDeviceProcAddr` luôn trả cửa API gọi được từ mã Windows (`native_stub`), và trả NULL đúng luật khi phần mở rộng chưa bật hoặc driver không có. Hai chỗ xin cùng một hàm phải nhận cùng một địa chỉ.
  - Handle giữ nguyên giá trị của driver, kể cả khi con trỏ heap của Android có thẻ ở byte cao. Không cắt, không che, không so sánh lớn nhỏ. Thử cả khi bật và tắt thẻ con trỏ trong manifest.
  - Con trỏ hàm cấp device: một `VkDevice` thì dùng hàm lấy từ device đó. Có từ hai device trở lên thì tra bảng băm theo con trỏ điều phối ở đầu đối tượng.
  - Callback từ driver vào mã Windows: `VkAllocationCallbacks`, `VkDebugUtilsMessengerCreateInfoEXT`, `VkDebugReportCallbackCreateInfoEXT`, `VkDeviceDeviceMemoryReportCreateInfoEXT`. Bộ cấp phát của game: truyền NULL xuống driver và ghi một dòng, vì driver gọi từ luồng riêng. Callback báo lỗi: hàm C đứng giữa gọi `guest_call`; nếu luồng của driver không có TEB thì xếp vào hàng đợi rồi giao cho một luồng tạo bằng `thread_start_host`.
  - Đi chuỗi `pNext`: bảng `sType` sinh từ `vk.xml`. Struct chỉ có trên Windows (toàn màn hình độc quyền, handle win32) được gỡ khỏi chuỗi hoặc dịch sang bản Android. Không bao giờ sửa vùng nhớ của game: chép phần đầu chuỗi vào vùng tạm 64 KB của luồng. `sType` lạ thì chuyển nguyên và ghi log một lần.
- **Đạt khi:** bài `vkproc.exe` gọi mọi hàm lấy được từ `GetProcAddress` của cả hai cấp mà không sập; bài bật debug utils nhận đủ thông điệp từ luồng của game và từ luồng của driver.

### D3-03 · Trạng thái máy khi bước vào driver
Mốc: M2 | Cỡ: S | Mức: bắt buộc | Cần trước: D3-01
- **Vì sao:** `set_mxcsr` hiện đổi thẳng FPCR của nhân. Game bật xóa số siêu nhỏ hoặc đổi cách làm tròn thì trình biên dịch shader của driver cũng tính theo kiểu đó, và shader ra khác.
- **Làm:** thêm cặp macro `VAO_DRIVER` và `RA_DRIVER` dùng trong mọi hàm sinh ra.
  - Nếu FPCR đang khác 0 thì đặt về 0 trước khi gọi và trả lại sau khi về.
  - Giữ luật "không đụng x18" của `jit.c`, vì driver có thể dùng thanh ghi đó cho ngăn xếp bảo vệ.
  - Driver chạy trên ngăn xếp C của luồng. Biên dịch shader cần ngăn xếp sâu, nên luồng do engine tạo xin 8 MB địa chỉ, chỉ tốn RAM khi chạm tới.
  - Xử lý tín hiệu: địa chỉ lỗi nằm trong thư viện driver thì ghi tên thư viện, độ lệch và lời gọi Vulkan gần nhất, rồi mới đưa cho SEH. Trang của game đang bị canh ghi hoặc `PAGE_GUARD` phải được mở trước khi đưa địa chỉ cho driver, vì nhân trả `EFAULT` thay cho tín hiệu.
- **Đạt khi:** bài thử đặt MXCSR ở 16 kiểu khác nhau, tạo cùng một pipeline, và mã nhị phân pipeline driver trả về giống nhau; ép lỗi trong driver thì log có đủ ba thông tin trên.

### D3-04 · vkMapMemory: địa chỉ và loại nhớ mà mã Windows nhìn thấy
Mốc: M2 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-01, MEM-01
- **Vì sao:** DXVK và VKD3D ghi thẳng vào nhớ GPU từ mã đã dịch. Có ba bẫy: địa chỉ quá 47 bit, lệnh nguyên tử trên vùng không bộ đệm, và ghi chậm vì giữ thứ tự kiểu x86.
- **Làm:**
  - Địa chỉ: máy có không gian 39 bit thì luôn đạt. Máy 48 bit: ưu tiên `VK_EXT_map_memory_placed` với địa chỉ do `map_low` chọn. Driver thiếu phần đó thì giữ chỗ trước toàn bộ phần địa chỉ trên 47 bit bằng `PROT_NONE`, để `mmap` của driver rơi xuống dưới.
  - Đăng ký mọi vùng đã ánh xạ vào bảng vùng của `nt_core.c`, để `VirtualQuery` trả đúng (MEM_MAPPED, PAGE_READWRITE) và để JIT biết đó là nhớ GPU.
  - Lệnh có khóa (`lock xadd`, `cmpxchg`) trên nhớ không bộ đệm có thể sinh SIGBUS trên ARM. Bắt tín hiệu đó, chạy lại đúng một lệnh bằng `interp.c` dưới một khóa chung, và đếm. Quá 1.000 lần mỗi giây ở một vùng thì ghi cảnh báo để chuyển vùng đó sang loại có bộ đệm.
  - Tốc độ ghi: khi luật thứ tự x86 đang bật, JIT dùng lệnh ghi có thứ tự cho mọi lần ghi, làm mất gộp ghi. Hàm `memcpy` và `rep movs` vào vùng GPU đi đường riêng bằng cặp lệnh ghi thường, kèm một rào chắn ở cuối.
  - Vùng đọc ngược: chọn loại có `HOST_CACHED` khi driver đưa ra. Không tự đổi cờ mà game xin; chỉ sắp lại thứ tự ưu tiên trong bảng loại nhớ, có công tắc.
- **Đạt khi:** ghi 256 MB vào nhớ tải lên từ mã Windows đạt ít nhất 80% tốc độ của chương trình C cùng máy; bài lệnh có khóa trên cả ba loại nhớ cho kết quả đúng; mọi địa chỉ trả về dưới 2^47 trên máy 39 bit và 48 bit.

### D3-05 · VK_KHR_win32_surface thành surface Android
Mốc: M2 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-01, GUI-01
- **Vì sao:** DXGI và game Vulkan tạo surface từ HWND. Android chỉ có `ANativeWindow`.
- **Làm:** bản đầu dùng swapchain của `libvulkan.so`, đủ để thấy hình; bộ trình riêng thay nó ở D3-18.
  - Báo `VK_KHR_win32_surface`, xuống dưới bật `VK_KHR_android_surface`. `vkCreateWin32SurfaceKHR` tìm cửa sổ gốc của HWND và lấy `ANativeWindow` từ GUI-01. Cửa sổ con hoặc cửa sổ không phủ màn hình cũng nhận surface, tạm vẽ rồi ghép.
  - Cỡ surface là vùng client của HWND, không phải cỡ màn hình. Đổi cỡ, thu nhỏ (0 x 0) trả đúng mã `VK_ERROR_OUT_OF_DATE_KHR` hoặc cỡ 0 như Windows, để DXVK dựng lại.
  - `vkGetPhysicalDeviceSurfaceCapabilitiesKHR` báo hướng xoay là "không xoay" và để hệ thống xoay hộ. Bản tối ưu ở D3-19.
  - Android thường không có định dạng BGRA cho cửa sổ (chưa kiểm trên mọi máy). DXVK và VKD3D tự chọn định dạng có sẵn rồi chép. Game Vulkan đòi đúng BGRA thì cấp ảnh trung gian.
  - App xuống nền làm mất surface: giữ swapchain ảo, bỏ khung, chờ surface mới, không để game nhận lỗi mất thiết bị.
- **Đạt khi:** `vktri.exe` hiện trên máy thật, đổi cỡ cửa sổ 100 lần, xuống nền rồi quay lại 20 lần, không lỗi và không rò handle.

### D3-06 · Hồ sơ khả năng: báo đúng cái có, ghi rõ cái bù
Mốc: M2 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-02
- **Vì sao:** Vigil PC báo có hơn 20 tính năng mà không hỏi driver, gồm vài thứ driver không có. Cách đó giúp DXVK khởi động nhưng từng làm trình biên dịch của driver sập ở clip và cull distance.
- **Làm:** tệp `engine/vk_caps.c` giữ một dòng cho mỗi tính năng, có một trong bốn trạng thái:
  - `thật`: driver có và qua bài thử nhanh. `bù đủ`: engine làm thay, có bài thử, báo là có. `bù có điều kiện`: báo là có vì mức Direct3D đòi, nhưng chỉ đúng với một số cách dùng; engine soi từng shader và từng pipeline, gặp cách dùng chưa bù thì trả lỗi tạo pipeline và ghi tên. `không`: báo là không.
  - Không có trạng thái "báo bừa". Tính năng driver nói có mà bài thử nhanh sai thì hạ xuống `không` hoặc `bù`.
  - Bài thử nhanh chạy một lần cho mỗi cặp máy và phiên bản driver, lưu vào tệp hồ sơ, khóa bằng `driverUUID` và `driverVersion`. Bộ đầu tiên: texel buffer qua descriptor buffer, divisor, BC, clip distance, subgroup ballot.
  - Xuất bảng này thành trang báo cáo cho người chơi: game đòi gì, máy có gì, phần nào đang bù.
- **Đạt khi:** chạy trên máy đo ra đúng các dòng "Máy đo" của bảng tính năng; tắt mọi phần bù thì DXVK và VKD3D từ chối tạo thiết bị kèm tên tính năng thiếu, không sập.

### D3-07 · Đóng gói DXVK và chạy mẫu D3D11 đầu tiên
Mốc: M2 | Cỡ: L | Mức: bắt buộc | Cần trước: D3-03, D3-04, D3-05, D3-06
- **Vì sao:** đây là phép thử cả chuỗi: JIT, bộ nạp, luồng, Vulkan, cửa sổ. Mọi game D3D8 tới D3D11 đi qua đây.
- **Làm:**
  - Thư mục `dll/` chứa bản nguyên, kèm số phiên bản, mã băm, giấy phép (DXVK: zlib) và lệnh dựng lại. `pe.c` tìm theo thứ tự: DLL cạnh EXE nếu người dùng chọn bản riêng, rồi bản của engine. Mặc định dùng bản của engine cho `d3d8`, `d3d9`, `d3d10core`, `d3d11`, `dxgi`, vì nhiều game kèm bản cũ.
  - Chọn bản theo khả năng: đủ yêu cầu 3.x thì dùng 3.x; Vulkan 1.3 có `maintenance5` thì 2.7.1; Vulkan 1.3 không có thì 2.4.1; thấp hơn thì 1.10.3. Phép chọn là hàm thuần trên hồ sơ D3-06, có bài thử với hồ sơ giả.
  - Hàm Windows còn thiếu mà DXVK 2.7.1 nhập, đã đếm từ chính DLL: `AllocateLocallyUniqueId`, `SetupDiGetClassDevsW`, `SetupDiEnumDeviceInterfaces`, `SetupDiGetDeviceInterfaceDetailW`, `SetupDiOpenDevRegKey`. Mới trả hằng số: `QueryDisplayConfig`, `GetDisplayConfigBufferSizes`, `DisplayConfigGetDeviceInfo`, `RegNotifyChangeKeyValue`, `IsDBCSLeadByteEx`, `SetProcessDPIAware`. Nhóm SetupDi là để đọc EDID của màn hình; trả một màn hình với EDID do engine dựng từ thông số thật.
  - Thử lần lượt: tạo thiết bị không cửa sổ, tam giác, khối lập phương có texture, chiều sâu, compute, đọc ngược.
- **Đạt khi:** mẫu D3D11 tự viết `guest/d3d11_mau.exe` ra ảnh giống ảnh chuẩn chụp trên Windows (sai không quá 1 mức màu ở mỗi kênh), chạy 10 phút không rò bộ nhớ.
- **Lùi:** `d3d11.dll` hỏng vì JIT thì chạy cùng bài với `--interp` để biết lỗi nằm ở bộ dịch hay ở Vulkan.

### D3-08 · Dàn so hình và lớp kiểm lỗi Vulkan
Mốc: M2 | Cỡ: L | Mức: bắt buộc | Cần trước: D3-05
- **Vì sao:** lỗi đồ họa hiếm khi làm sập, chỉ làm sai hình. Không có so hình tự động thì mọi tối ưu về sau đều mù.
- **Làm:**
  - `tools/sohinh.py`: so từng điểm với ngưỡng, thêm một chỉ số cảm nhận, xuất ảnh khác biệt. Ảnh chuẩn chụp trên Windows bằng GPU thật và bằng WARP, lưu kèm tên driver.
  - Chế độ khung cố định của engine: đồng hồ, số ngẫu nhiên và nhịp trình do bài thử điều khiển, để hai lần chạy ra cùng khung.
  - Bản gỡ lỗi kèm `VK_LAYER_KHRONOS_validation` cho arm64, bật bằng tham số. Lỗi được gộp theo mã VUID; bản gốc DXVK hoặc VKD3D tự sinh thì vào danh sách đã biết, có ghi lý do.
  - Thu và phát lại: dùng lớp GFXReconstruct đặt dưới `vulkan-1.dll` để thu một đoạn game thật, rồi phát lại thẳng trên máy. Nhờ vậy đo GPU và so hình mà không phải mở game.
- **Đạt khi:** cố ý đổi một hệ số trộn màu thì dàn báo đỏ; toàn bộ mẫu của D3-07 chạy với lớp kiểm lỗi mà không có lỗi mới do engine sinh ra; phát lại một đoạn thu 300 khung cho cùng ảnh ba lần.

## Nhóm B: đủ cho game D3D9 tới D3D11

### D3-09 · Cửa nhanh cho các hàm vkCmd*
Mốc: M3 | Cỡ: M | Mức: nên | Cần trước: D3-07
- **Vì sao:** mỗi khung có hàng nghìn tới hàng chục nghìn lời gọi `vkCmd*`. Hiện mỗi lời gọi API rời mã dịch, qua `native_call`, hai lần ghi nguyên tử có thứ tự toàn phần, rồi quay lại vòng chạy.
- **Làm:**
  - Đo trước: thêm bộ đếm số lời gọi và thời gian ở cửa, in theo từng hàm mỗi khung.
  - Bộ sinh `vkgen.py` đánh dấu hàm "lá": không callback, không chờ, không đụng cửa sổ. Với hàm lá, sinh một mẩu ARM64 riêng: nạp x0 tới x7 từ thanh ghi khách, dời tham số ngăn xếp, gọi thẳng con trỏ driver, đặt lại RSP và RIP, nhảy tiếp trong mã dịch.
  - JIT gặp `call` tới cửa hàm lá đã biết địa chỉ thì chèn thẳng mẩu đó vào khối. Lời gọi qua bảng con trỏ (cách DXVK dùng) thì tra bảng khối như thường, và mẩu này đăng ký như một khối đã dịch.
  - Chỉ cất những thanh ghi khách đang sống trong thanh ghi mà ARM64 cho phép hàm gọi làm hỏng. Vẫn phải để luồng khác tạm dừng được: đặt cờ `in_api` bằng lệnh ghi thường kèm rào chắn phía người dừng.
  - Không gom lệnh vào bộ đệm riêng rồi phát lại: driver đã ghi vào command buffer, gom thêm chỉ thêm một lần chép. Chỉ gom khi D3-36 cần nhìn trước.
- **Đạt khi:** bài gọi `vkCmdDraw` 10 triệu lần từ mã Windows tốn không quá 3 lần bản C cùng máy; đếm và so trong một game D3D11 thật cho thấy thời gian ở cửa giảm; mọi bài SEH và tạm dừng luồng vẫn đạt.
- **Lùi:** công tắc `VIGIL_VKFAST=0` quay về cửa thường.

### D3-10 · Texture nén BC trên GPU không có BC
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: D3-07, D3-08
- **Vì sao:** gần như mọi game PC dùng BC1 tới BC7. Driver Mali đã đo không có, và để thô thì bộ nhớ phình 4 tới 8 lần.
- **Làm:** tệp `engine/vk_bc.c`, chỉ hoạt động khi driver thiếu `textureCompressionBC`.
  - Bảng đổi: BC1, BC2, BC3, BC7 sang ASTC 4x4 bằng compute shader sẵn có của Prism; BC4 sang R8, BC5 sang RG8 (có dấu thì SNORM); BC6H sang RGBA16F, hoặc ASTC HDR nếu driver có và sai số qua ngưỡng. Không có ASTC thì về RGBA8.
  - Chặn `vkCreateImage`, `vkCreateImageView`, `vkGetPhysicalDeviceFormatProperties2`, `vkGetImageMemoryRequirements`, `vkGetDeviceImageMemoryRequirements`, `vkGetImageSubresourceLayout`, và danh sách định dạng của ảnh đổi kiểu được.
  - `vkCmdCopyBufferToImage`: ghi một lượt compute ngay tại chỗ trong command buffer của game, đọc bộ đệm nguồn (thêm quyền dùng làm storage lúc tạo), ghi ảnh đích. Sau đó trả lại pipeline compute, descriptor và push constant mà game đang gắn. Hàng đợi chỉ biết chép thì chuyển lượt này sang hàng đợi có compute.
  - Trường hợp khó: chép giữa ảnh BC và ảnh `R32G32(B32A32)_UINT`, chép ảnh BC ra bộ đệm, game tự nén BC bằng GPU. Ảnh có cờ xem theo khối hoặc bị chép ra thì giữ thêm một ảnh bóng chứa khối gốc; ghi vào ảnh bóng thì đánh dấu bẩn và giải nén trước lần đọc kế tiếp.
  - Khi vùng chép lệch, mip nhỏ hơn 4 điểm, mảng, khối lập phương, ảnh 3D: mỗi loại một bài thử.
  - Bộ nhớ tạm có trần. Đạt trần thì chia theo dải hàng bội 4, không chờ GPU giữa khung nếu còn chỗ.
- **Đạt khi:** `test_bc67` và `test_bc_gpu` của Prism đạt ở đường mới; mỗi định dạng so với bản giải nén chuẩn: PSNR từ 45 dB trở lên cho ASTC và đúng từng bit cho BC4, BC5, BC6H; một cảnh thật so hình với máy có BC không thấy khác quá ngưỡng của D3-08.
- **Lùi:** công tắc ép RGBA8 để đối chiếu.

### D3-11 · Vá SPIR-V: clip, cull, khung dây, cắt chiều sâu, định dạng scaled
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: D3-06, D3-08
- **Vì sao:** DXVK đòi clip distance, cull distance và vẽ khung dây; driver đã đo thiếu cả ba. Game dùng clip distance cho mặt nước và gương.
- **Làm:** một bộ đọc SPIR-V gọn `engine/spv.c` (đi một lượt, chỉ mục theo id, chỉ chép khi cần sửa), dùng chung cho mọi phép vá. Chặn cả `vkCreateShaderModule` lẫn mã nằm thẳng trong pipeline.
  - Clip distance: đổi thành biến nội suy, fragment shader bỏ điểm ảnh khi giá trị âm. Pipeline không có fragment shader thì thêm một cái rỗng. Kết quả giống phần cứng trừ mép khử răng cưa, phải chạy theo mẫu khi có MSAA.
  - Cull distance: cần biết cả ba đỉnh. Có `fragment_shader_barycentric` thì đọc giá trị từng đỉnh và bỏ cả tam giác; không có thì gán một giá trị phẳng và đánh dấu "bù có điều kiện".
  - `polygonMode` LINE và POINT: đổi pipeline sang danh sách đoạn hoặc điểm, dựng bộ chỉ số mới bằng compute lúc vẽ, nhớ kết quả theo bộ đệm chỉ số. Có tessellation hoặc geometry shader thì chưa bù.
  - Thiếu `depth_clip_enable`: bật kẹp chiều sâu và bỏ điểm ảnh nằm ngoài khoảng trong shader.
  - Định dạng đỉnh `USCALED`, `SSCALED`: khai báo số nguyên rồi đổi sang số thực trong vertex shader.
  - Chỉ vá shader có dùng tới. Kết quả vá nhớ theo mã băm, khóa có số phiên bản của bộ vá.
- **Đạt khi:** nhóm `d3d12_clip_cull_distance.c` của bộ thử VKD3D và một bài D3D9 dùng mặt phẳng cắt cho đúng hình; mọi mô-đun sau khi vá qua `spirv-val`; 10.000 shader thu từ game chạy qua bộ đọc dưới bộ dò lỗi nhớ, không lỗi.

### D3-12 · Lỗi riêng của driver và driver thay thế
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: D3-06
- **Vì sao:** cùng một GPU mà hai phiên bản driver khác nhau có lỗi khác nhau. Trên Adreno, driver mở Turnip thường đủ tính năng hơn; README của VKD3D-Proton nhắc tới Turnip, còn DXVK không hỗ trợ chính thức driver di động.
- **Làm:**
  - Bảng lỗi `engine/vk_quirks.c` xếp theo `driverID`, khoảng `driverVersion` và **bài thử nhanh**, không theo tên máy hay tên game. Mỗi dòng có: triệu chứng, cách tránh, bài thử chứng minh, công tắc tắt. Hướng tìm ban đầu, đều chưa kiểm trừ khi ghi khác: Mali (texel buffer trong descriptor buffer sai [đo], trình biên dịch sập khi có cull distance [đo], thư viện pipeline đồ họa bị tắt trong chế độ tương thích của Vigil PC, nguyên nhân chưa kiểm); Adreno bản hãng (giới hạn số descriptor, định dạng scaled, subgroup); Xclipse; PowerVR (geometry shader, số set).
  - Mất thiết bị: khi driver trả `VK_ERROR_DEVICE_LOST`, ghi năm lần nộp cuối, pipeline đang gắn, bộ nhớ đang dùng. Game nhận đúng mã `DXGI_ERROR_DEVICE_REMOVED` qua DXVK hoặc VKD3D. Không tự khởi động lại thiết bị giấu game.
  - Driver thay thế: nạp bằng `libadrenotools`, không cần root, chỉ trong tiến trình của app. Chỉ nhận gói do người dùng chọn hoặc gói mở có giấy phép cho phép phát kèm (Turnip theo MIT). Không phát kèm driver của hãng. Kiểm mã băm, chạy bộ thử nhanh, hỏng thì về driver máy ở lần mở sau.
  - Mỗi driver có thư mục cache riêng.
- **Đạt khi:** trên mỗi máy của dàn TST-01, bảng lỗi tự sinh ra cùng kết quả sau ba lần chạy; gắn một gói driver hỏng thì app vẫn mở được bằng driver máy.
- **Lùi:** máy không nạp được driver ngoài thì dùng driver hãng với các phần bù.

### D3-13 · DXGI: adapter, chế độ màn hình, toàn màn hình
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-07, GUI-01
- **Vì sao:** phần lớn game hỏi danh sách chế độ màn hình, đổi sang toàn màn hình độc quyền, rồi lưu lựa chọn đó. Trả sai là màn hình đen hoặc cửa sổ 0 x 0.
- **Làm:** `dxgi.dll` là của DXVK, engine lo phần bên dưới nó.
  - `user32`: `EnumDisplayDevices`, `EnumDisplaySettingsEx`, `ChangeDisplaySettingsEx`, `EnumDisplayMonitors`, `GetMonitorInfo`, `QueryDisplayConfig` phải nói cùng một chuyện: một màn hình, danh sách độ phân giải tiêu chuẩn từ 640x480 tới cỡ thật của máy, tần số quét thật lấy từ Android, tọa độ gốc 0,0.
  - Đổi chế độ là đổi cỡ màn hình ảo, không đụng màn hình thật; ảnh được phóng khi trình. Gửi `WM_DISPLAYCHANGE`, `WM_SIZE`, `WM_ACTIVATEAPP` đúng thứ tự, và trả lại chế độ cũ khi game mất tiêu điểm.
  - Chuỗi thử toàn màn hình: vào, ra, Alt+Tab, đổi độ phân giải khi đang toàn màn hình, `ResizeTarget` rồi `ResizeBuffers`, hai swapchain, tắt cửa sổ khi đang toàn màn hình.
  - Mô tả adapter: tên, mã hãng, mã thiết bị là số thật của GPU. LUID phải ổn định trong một phiên và khớp giữa DXGI, Vulkan và D3DKMT. Game kén hãng lạ thì có lựa chọn cho từng ứng dụng, người dùng tự bật, ghi rõ trong báo cáo; không dùng để qua kiểm tra bản quyền.
  - Giao diện `IDXGIFactory1` tới `7`, `IDXGIAdapter4`, `IDXGIOutput6`, kiểm `CheckFeatureSupport(ALLOW_TEARING)`: để DXVK trả lời, engine chỉ có bài thử.
- **Đạt khi:** `guest/dxgi_mode.exe` đi hết chuỗi trên 50 vòng, mỗi bước đối chiếu với nhật ký chụp trên Windows: cùng mã trả về, cùng thứ tự thông điệp cửa sổ.

### D3-14 · DXGI: vật chờ, độ sâu hàng đợi, thống kê khung
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-07, SYN-01
- **Vì sao:** engine game dùng `GetFrameLatencyWaitableObject`, `SetMaximumFrameLatency` và `GetFrameStatistics` để giữ nhịp. Số đo của Vigil PC cho thấy CPU và GPU chờ nhau mỗi khung.
- **Làm:**
  - Vật chờ phải là semaphore thật của `nt_thread.c`, chờ được bằng `WaitForMultipleObjects` cùng vật khác.
  - `present_id` và `present_wait` do bộ trình của engine cấp (D3-18). Khi chưa có, DXVK và VKD3D dùng fence, độ trễ cao hơn một chút.
  - `GetFrameStatistics` và `DwmGetCompositionTimingInfo` lấy cùng một nguồn giờ: mốc ảnh lên màn hình của D3-19, đổi sang đơn vị `QueryPerformanceCounter`.
  - Cho phép thêm 0, 1 hoặc 2 khung đệm so với số game xin, tắt mặc định, là lựa chọn của người chơi vì làm trễ điều khiển. Không báo fence xong sớm trong bất kỳ trường hợp nào.
  - Cắm sổ khung ở bốn chỗ: bắt đầu khung, ngủ chờ vật chờ, lần nộp cuối, ảnh lên màn hình.
- **Đạt khi:** bài thử với độ sâu 1, 2, 3 cho số khung nằm giữa CPU và màn hình đúng bằng số xin; `GetFrameStatistics` tăng đều và khớp nhịp quét đo bằng Perfetto, lệch dưới 1 ms.

### D3-15 · Direct3D 9, 9Ex và 8
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-07, D3-10, D3-11
- **Vì sao:** một lượng lớn game nhẹ hơn dùng D3D9. D3D9Ex còn được trình duyệt cũ, trình phát video và trình khởi chạy dùng.
- **Làm:** dùng `d3d9.dll` và `d3d8.dll` của DXVK nguyên bản. Bản 2.7.1 nhập `d3d9` cho `d3d8`, và thiếu ít hàm Windows (xem D3-07).
  - Phần của engine: mất thiết bị khi đổi toàn màn hình (`D3DERR_DEVICELOST`, `Reset`) phụ thuộc thông điệp cửa sổ đúng thứ tự; con trỏ chuột phần cứng `SetCursorProperties` nối vào con trỏ của GUI-01; `GetDC` trên mặt vẽ nối vào `nt_gdi.c`; `StretchRect` ra cửa sổ con; `PresentEx`, `D3DSWAPEFFECT_FLIPEX`, `WaitForVBlank`, `GetRasterStatus`.
  - Hàm cố định: mặt phẳng cắt, sương mù, điểm vẽ lớn, `D3DFILL_WIREFRAME` đều qua D3-11.
  - Định dạng hiếm: `D3DFMT_R8G8B8`, `X8L8V8U8`, `ATI1`, `ATI2`, `INTZ`, `DF24`, `NULL`, `A2C`; mỗi loại một ô trong bài thử.
  - `D3DPERF_*` là hàm rỗng đúng kiểu trả về. FPU: D3D9 đặt x87 về 24 bit nếu không có `D3DCREATE_FPU_PRESERVE`; `_controlfp` phải ảnh hưởng tới x87 của engine.
- **Đạt khi:** bộ mẫu D3D9 tự viết (20 cảnh, mỗi cảnh một tính năng) so hình đạt; ba game D3D9 trong danh sách TST-01 chơi từ đầu tới màn thứ hai không lỗi hình ghi nhận được.

### D3-16 · Direct3D 10, 10.1 và thư viện Effects
Mốc: M3 | Cỡ: M | Mức: nên | Cần trước: D3-07
- **Vì sao:** DXVK chỉ phát `d3d10core.dll`. Game D3D10 còn gọi `d3d10.dll` và `d3d10_1.dll` (29 hàm chưa có trong bảng độ phủ).
- **Làm:** viết `engine/dx/d3d10.c` theo tài liệu công khai của Microsoft.
  - `D3D10CreateDevice`, `D3D10CreateDeviceAndSwapChain`, bản 10.1: tạo adapter qua DXGI rồi gọi `D3D10CoreCreateDevice` của DXVK.
  - `D3D10CreateBlob`, trạng thái khối, `D3D10ReflectShader`, `D3D10GetInputSignatureBlob`: đọc hộp chứa DXBC.
  - Effects (`fx_4_0`, `fx_4_1`): đọc định dạng nhị phân, dựng cây biến, kỹ thuật, lượt; `Apply` đổi thành lời gọi thiết bị. Đối tượng COM viết bằng C với bảng hàm là cửa API, nên dùng chung một khung COM nhỏ `engine/com.h` cho mọi DLL trong chương này.
  - `D3D10CompileShader` và bạn: chuyển sang `d3dcompiler_47` (D3-17).
- **Đạt khi:** các mẫu D3D10 trong DirectX SDK cũ mà người dùng tự có chạy đúng hình; bài đọc 50 tệp hiệu ứng đã biên dịch cho cùng danh sách biến như Windows.

### D3-17 · d3dcompiler, D3DX và dxcompiler
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-07
- **Vì sao:** nhiều game biên dịch shader HLSL lúc chạy bằng `d3dcompiler_43` hoặc `47`, và dùng `d3dx9_43`, `d3dx10`, `d3dx11`. Thiếu là game thoát với hộp thoại báo thiếu DLL.
- **Làm:**
  - Ưu tiên tệp thật mà game mang theo: cạnh EXE, hoặc trong thư mục cài kèm (`_CommonRedist`, `DirectX`, `Redist`). Viết bộ mở tệp CAB để lấy DLL từ gói cài DirectX nằm trong chính bộ game của người dùng. Engine không phát kèm tệp của Microsoft.
  - Chạy tệp thật bằng JIT. `d3dcompiler_47.dll` là mã x64 thường, đây cũng là bài thử tốt cho bộ dịch.
  - Khi không có tệp: `D3DCreateBlob`, `D3DReflect`, `D3DGetBlobPart`, `D3DStripShader`, `D3DDisassemble` tối thiểu viết được từ định dạng DXBC. Còn `D3DCompile` cần một trình biên dịch HLSL.
  - `dxcompiler.dll` có mã nguồn mở của Microsoft, giấy phép cho phát kèm. `dxil.dll` ký xác nhận là tệp đóng, chỉ dùng bản game mang theo; VKD3D không đòi chữ ký.
- **Đạt khi:** 200 shader HLSL mẫu biên dịch bằng `d3dcompiler_47.dll` thật trong engine cho DXBC giống từng byte bản trên Windows; game mẫu thiếu D3DX nhưng có thư mục cài kèm chạy được mà không phải cài tay.
- **Lùi:** cần chủ dự án quyết có dùng thư viện mở của bên thứ ba cho `D3DCompile` hay không, vì luật hiện chỉ cho dùng nguyên bản DXVK và VKD3D-Proton. Chưa quyết thì báo tên DLL thiếu và cách lấy hợp lệ.

### D3-18 · Bộ trình riêng trên ASurfaceControl
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: D3-05, D3-08
- **Vì sao:** swapchain có sẵn của Android không cho biết lúc ảnh thật sự lên màn hình, không cho đổi chế độ tự do, và chỉ gắn với một cửa sổ. Engine cần cả ba, và cần chồng cửa sổ GDI lên hình Vulkan.
- **Làm:** `engine/vk_wsi.c`, swapchain ảo nằm trong `vulkan-1.dll`.
  - Mỗi swapchain có N ảnh, N từ 3 tới 5 theo chế độ và số game xin. Mỗi ảnh là một `AHardwareBuffer` nhập vào Vulkan. Mỗi HWND có surface được một `ASurfaceControl` con, nên thứ tự chồng cửa sổ do Android ghép.
  - `vkAcquireNextImageKHR`: lấy ảnh rảnh, nhập fence nhả của hệ thống thành semaphore (`SYNC_FD`). `vkQueuePresentKHR`: xuất semaphore của game thành fence, đưa vào `ASurfaceTransaction_setBuffer`. Không chờ CPU ở cả hai đầu.
  - FIFO: mỗi nhịp quét một ảnh, theo thứ tự. MAILBOX: ảnh mới thay ảnh đang chờ. IMMEDIATE và cờ cho phép xé hình: xử lý như MAILBOX, vì Android không xé hình; ghi rõ điều này trong báo cáo.
  - Tự cấp `VK_KHR_present_id`, `VK_KHR_present_wait`, `VK_KHR_swapchain_maintenance1` từ callback hoàn tất của giao dịch.
  - Cỡ khác nhau giữa ảnh game và cửa sổ: để hệ thống phóng, có lựa chọn giữ tỷ lệ.
  - Khi mất surface: giữ ảnh, bỏ giao dịch, nối lại khi có surface mới. Khi app bị thu hồi, trả mọi fence.
- **Đạt khi:** bài trình 10.000 khung ở ba chế độ với 3 ảnh: không rò, thứ tự đúng, `present_wait` trả về trong vòng một nhịp quét sau mốc lên màn hình của Perfetto; hộp thoại GDI hiện đúng trên hình 3D.
- **Lùi:** API Android quá cũ hoặc driver không nhập được `AHardwareBuffer` thì dùng đường D3-05.

### D3-19 · Nhịp trình, tần số quét, hướng xoay, mốc trễ
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-18, SYN-01
- **Vì sao:** khung trung bình tốt mà khoảng cách không đều thì mắt vẫn thấy giật. Màn 120 Hz chỉ cho khoảng cách là bội của 8,3 ms.
- **Làm:**
  - Nối `nhip_pace` vào `ASurfaceTransaction_setDesiredPresentTime`. Nhịp quét lấy từ `AChoreographer`, làm tròn thời điểm trình về nhịp gần nhất. Không bao giờ giữ ảnh quá một nhịp.
  - Tần số: gọi `ANativeWindow_setFrameRate` hoặc bản của giao dịch theo nhịp đang đạt: 30, 40, 45, 60, 90, 120. Chỉ đổi sau 3 giây ổn định, vì đổi tần số có thể nháy màn hình.
  - Trần khung: người chơi chọn, làm tròn về ước của tần số quét, ghìm ở đầu khung chứ không ở lúc trình.
  - Hướng xoay: màn hình gốc dọc mà game ngang. Đo hai cách: để hệ thống xoay, hoặc xoay ở lượt chép cuối. Chọn theo số đo thời gian GPU, nhớ theo máy.
  - Mốc trễ: thời điểm đọc nhập liệu, bắt đầu khung, nộp cuối, GPU xong, lên màn hình; ghi vào sổ khung. Đưa số này cho nhạc trưởng.
- **Đạt khi:** trên bài mẫu có tải thay đổi, độ lệch giữa hai ảnh liên tiếp giảm ít nhất 25% so với không giãn nhịp, FPS trung bình không giảm quá 1%; độ trễ tự báo khớp phép đo ngoài trong 5 ms.
- **Lùi:** công tắc tắt giãn nhịp.

### D3-20 · HUD, chụp màn hình và quay
Mốc: M3 | Cỡ: S | Mức: nên | Cần trước: D3-18
- **Vì sao:** người chơi và người đo đều cần thấy số ngay trên máy. Dàn so hình cần ảnh đúng từng điểm.
- **Làm:** HUD là một `ASurfaceControl` riêng nằm trên game, vẽ bằng CPU vài lần mỗi giây, nên không chen vào lệnh GPU của game. Nội dung: FPS, thời gian khung chậm nhất, thời gian CPU, GPU, chờ, bộ nhớ GPU, bản DXVK hoặc VKD3D, phần bù nào đang chạy. Chụp màn hình: chép ảnh swapchain ra PNG trước khi phóng, phím `Print Screen` và `PrintWindow` nhận cùng ảnh. Quay phim để cho hệ điều hành.
- **Đạt khi:** bật HUD làm thời gian GPU tăng dưới 0,1 ms; ảnh chụp giống ảnh đọc ngược từ swapchain từng điểm ảnh.

### D3-21 · Cache shader và pipeline trên đĩa
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-07
- **Vì sao:** pipeline phải biên dịch lại mỗi lần mở là nguyên nhân giật rõ nhất. DXVK đã bỏ cache trạng thái từ 2.7 và dựa vào cache của driver, mà app Android không tự có chỗ lưu đó.
- **Làm:**
  - `vulkan-1.dll` giữ một `VkPipelineCache` ngầm cho mỗi thiết bị. Lời gọi tạo pipeline không có cache thì gắn vào; có cache của game thì giữ nguyên của game và gộp sau. Không gắn cache khi chuỗi có `pipeline_binary`, vì luật Vulkan cấm.
  - Tệp: `<ổ C>/../cache/vk/<mã game>/<driverUUID>-<driverVersion>-<phiên bản bộ vá>.bin`. Phần đầu có mã băm nội dung; ghi ra tệp tạm rồi đổi tên; ghi sau 30 giây yên hoặc khi thoát, trên luồng nền.
  - Đổi driver thì tạo tệp mới, giữ tệp cũ tới khi quá trần dung lượng.
  - Cache riêng của VKD3D (`vkd3d-proton.cache`) và cache mã trung gian của DXVK 3.x nằm trong `AppData\Local` của ổ C ảo, đặt đường dẫn bằng biến môi trường cho dễ dọn.
  - Chia sẻ giữa các máy: chỉ chia danh sách pipeline (D3-34), không chia mã nhị phân, vì mã nhị phân gắn với từng driver.
- **Đạt khi:** mở lần hai của mẫu có 500 pipeline tốn dưới 15% thời gian tạo pipeline của lần đầu; tệp bị cắt cụt, sai một byte hoặc của driver khác thì bị bỏ, không sập.

### D3-22 · Video đưa vào texture
Mốc: M3 | Cỡ: M | Mức: nên | Cần trước: D3-07, SND-01
- **Vì sao:** phim mở đầu của game đi qua Media Foundation hoặc DirectShow rồi đưa khung vào texture D3D. Phần giải mã thuộc chương 4; phần giao khung thuộc chương này.
- **Làm:**
  - Trình quản lý thiết bị `IMFDXGIDeviceManager`, `DXVA2CreateDirect3DDeviceManager9` và khóa giữa hai luồng.
  - Khung từ bộ giải mã phần cứng Android là `AHardwareBuffer` YUV. Nhập vào Vulkan, đổi sang NV12 bằng compute rồi ghi vào texture mà game chờ. Không nhập được thì chép qua CPU.
  - `ID3D11VideoDevice` và bộ xử lý video: dùng phần DXVK có. Nếu game hỏi cấu hình giải mã phần cứng thì trả danh sách rỗng, để Media Foundation tự chọn đường phần mềm phía engine.
  - `dxva2.dll`: `DXVA2CreateVideoService` trả bộ xử lý phần mềm; nhóm chỉnh độ sáng màn hình trả "không hỗ trợ".
  - Màu: BT.601 với BT.709, dải hẹp với dải đầy; mỗi tổ hợp một ảnh chuẩn.
- **Đạt khi:** mẫu phát H.264 1080p vào texture D3D11 và D3D9, so 100 khung với ảnh chuẩn sai không quá 2 mức; tiếng và hình lệch dưới 40 ms.

### D3-23 · Ngân sách bộ nhớ GPU
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: D3-07, MEM-01
- **Vì sao:** GPU điện thoại dùng chung RAM. Driver thường báo cả RAM là nhớ đồ họa, game tin và nạp tới khi Android giết app. Vigil PC từng ghi Elden Ring đạt đỉnh khoảng 3,1 GB cấp phát Vulkan ngay ở màn tiêu đề [đo], và hai lượt bị đóng vì hết nhớ.
- **Làm:**
  - Một sổ nhớ chung `engine/ngan_sach.c`: RAM của game, nhớ GPU, mã đã dịch, cache. Có một trần duy nhất tính từ RAM trống thật lúc mở, không từ tên máy.
  - Cỡ heap báo ra và `VK_EXT_memory_budget` lấy từ sổ này; DXGI `QueryVideoMemoryInfo` và `DedicatedVideoMemory` theo đó mà đúng. Mức khởi đầu đề xuất cho phần GPU là 35% RAM vật lý, tức khoảng 2,8, 4,2 và 5,6 GB trên máy 8, 12 và 16 GB. Đây là điểm bắt đầu để đo, chưa kiểm.
  - Giữ chỗ trong sổ trước khi gọi `vkAllocateMemory`, hoàn lại khi hỏng. Vượt trần thì trả `VK_ERROR_OUT_OF_DEVICE_MEMORY` đúng luật, để DXVK và VKD3D tự nhả bớt.
  - Android báo thiếu nhớ: hạ ngân sách báo ra, để trình quản lý nhớ của DXVK, VKD3D và game tự giảm. Không tự bỏ nội dung texture sau lưng game.
  - Ảnh tạm dùng `LAZILY_ALLOCATED` khi chỉ sống trong một lượt vẽ. Theo dõi khối lớn còn trống nhiều để biết có nên giảm cỡ khối hay không.
  - Giới hạn cỡ texture theo driver, không giảm texture của game.
- **Đạt khi:** mẫu nạp texture tới khi hết ngân sách nhận lỗi đúng và chạy tiếp; tổng trong sổ lệch dưới 5% so với số nhớ GPU mà Android báo; chơi 30 phút trên máy 8 GB không bị đóng vì hết nhớ, với một game nằm trong danh sách.

## Nhóm C: Direct3D 12

### D3-24 · VKD3D-Proton tạo thiết bị và chạy bộ mẫu
Mốc: M4 | Cỡ: L | Mức: bắt buộc | Cần trước: D3-07, D3-10, D3-11, D3-25, D3-26
- **Vì sao:** mọi game D3D12, trong đó có Elden Ring, đi qua `d3d12.dll` và `d3d12core.dll` của VKD3D-Proton.
- **Làm:**
  - Đóng gói bản 3.2 nguyên bản, kèm giấy phép LGPL, mã nguồn đúng phiên bản và lệnh dựng. Nối với `dxgi.dll` của DXVK. Hỗ trợ thư mục `D3D12\` của Agility SDK: game mang `d3d12core.dll` riêng thì vẫn dùng bản của engine và báo số phiên bản SDK hợp lý.
  - Lập bảng mức tính năng từ mã nguồn 3.2: 11_1 cần `logicOp`, ghi nhớ từ vertex shader và từ 64 bộ đệm, 64 ảnh ghi mỗi tầng; 12_0 thêm tài nguyên chia ô bậc 2, gắn tài nguyên bậc 2 và đọc UAV nhiều định dạng; 12_1 thêm ROV và quét thận trọng. Engine không sửa DLL để ép mức; mức chỉ lên khi hồ sơ D3-06 lên.
  - Mức shader: đủ nhóm phép subgroup thì 6.0, có điều khiển số siêu nhỏ thì 6.2 trở lên. Ghi lại mức thật của từng máy.
  - Hàm Windows còn thiếu mà `d3d12core.dll` nhập: 14 hàm `D3DKMT*` (D3-28), `CreateDXGIFactory1` (do DXVK cấp). Phần còn lại đã có.
  - Biến `VKD3D_CONFIG` và cache đặt theo từng ứng dụng, từ hồ sơ khả năng, không theo tên EXE.
- **Đạt khi:** hai demo có sẵn trong mã nguồn (`triangle`, `gears`) và 10 mẫu D3D12 chính thức của Microsoft chạy đúng hình: gắn tài nguyên, lệnh gián tiếp, compute, nhiều luồng ghi lệnh, trộn, đọc ngược, texture, bộ đệm hằng, gói lệnh, trạng thái pipeline.
- **Lùi:** máy không đủ điều kiện buộc thì `D3D12CreateDevice` trả đúng mã lỗi và báo cáo nêu tên điều kiện thiếu; game có đường D3D11 sẽ tự chuyển.

### D3-25 · Bù instance divisor và độ lệch texel buffer
Mốc: M4 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-06
- **Vì sao:** hai điều kiện này làm VKD3D-Proton 3.2 nguyên bản từ chối driver máy đo. Vigil PC phải vá DLL, và bản vá đó chỉ tạo được thiết bị khi tệp chạy tên `eldenring.exe` [đo].
- **Làm:** đưa phần bù xuống `vulkan-1.dll` để DLL giữ nguyên bản và mọi game đều được.
  - Divisor: báo `VK_EXT_vertex_attribute_divisor` khi driver chỉ có bản KHR thiếu nghĩa. Tỷ lệ 0: gắn bộ đệm đỉnh với bước 0 và dời địa chỉ tới phần tử của instance đầu. Instance đầu khác 0: dời địa chỉ từng luồng theo `instance đầu / tỷ lệ * bước` rồi vẽ với instance đầu bằng 0, đồng thời truyền số gốc cho shader có đọc `BaseInstance`.
  - Vẽ gián tiếp: tham số nằm trên GPU, nên chạy một lượt compute viết lại lệnh và địa chỉ, dùng device address. Có trần số lệnh, quá trần thì chia lượt.
  - Texel buffer ghi được phải chẵn 64 byte trên máy đo: cửa Vulkan không biết shader sẽ đọc view nào nên không bù trọn vẹn được. Hướng 1: tạo view ở địa chỉ chẵn thấp hơn và cất phần dư vào một bảng do bộ vá SPIR-V đọc, theo chỉ số descriptor. Hướng 2: giữ một bản vá nhỏ cho VKD3D, công khai mã theo LGPL và đề nghị dự án gốc nhận.
  - Thử hướng 1 trước. Kết quả của hướng 1 quyết định có cần xin ngoại lệ cho luật "nguyên bản" hay không.
- **Đạt khi:** DLL nguyên bản, mã băm khớp, tạo được thiết bị 11_0 trên máy đo với EXE tên bất kỳ; 256 tổ hợp divisor, 1.024 phép căn địa chỉ và các ca gián tiếp trong bài thử cũ của dự án đạt; nhóm thử texel buffer của VKD3D không thêm lỗi.
- **Lùi:** hướng 2, sau khi chủ dự án đồng ý.

### D3-26 · Descriptor: ba mô hình và đường ghi nhanh
Mốc: M4 | Cỡ: L | Mức: bắt buộc | Cần trước: D3-06, D3-09
- **Vì sao:** game D3D12 ghi rất nhiều descriptor từ nhiều luồng. Ở Vigil PC, đường ghi này chiếm khoảng 8 tới 9% thời gian luồng phụ [đo], một phần vì phải xếp thứ tự qua nhật ký chung để gửi sang tiến trình khác. Lý do đó nay không còn.
- **Làm:**
  - Để VKD3D tự chọn theo thứ tự nó có: heap, buffer, rồi set. Engine quyết định phần mở rộng nào được báo dựa vào bài thử nhanh.
  - Đường set: `vkUpdateDescriptorSets` và bản có mẫu là hàm lá của D3-09, gọi thẳng driver từ nhiều luồng. Không khóa thêm, vì VKD3D đã bảo đảm không ghi trùng.
  - Bài thử `descriptor_buffer`: mỗi loại descriptor (CBV, SRV thô, SRV có định dạng, UAV có định dạng, ảnh, ảnh ghi, sampler) 20 lượt với chỉ số khác nhau. Sai một loại là không báo phần mở rộng.
  - Dùng lại kết quả đã kiểm: descriptor vùng nhớ trên máy đo chỉ phụ thuộc địa chỉ và cỡ, đúng 200.000 trên 200.000 cặp. Có thể làm `vkGetDescriptorEXT` cho vùng nhớ bằng phép tính, bật khi bài đối chứng lúc mở máy đạt.
  - Kiểm bộ nhớ: heap một triệu descriptor tốn bao nhiêu ở mỗi mô hình, đưa vào sổ ngân sách.
- **Đạt khi:** `descriptor_performance` và `d3d12_bindless.c`, `d3d12_descriptors.c` của bộ thử đạt; trên cùng cảnh Elden Ring, phần CPU của việc ghi descriptor giảm ít nhất một nửa so với Vigil PC.
- **Lùi:** ép mô hình set bằng cách không báo hai phần mở rộng kia; VKD3D cũng nhận `VKD3D_DISABLE_EXTENSIONS`.

### D3-27 · Các phần bù nhỏ còn lại
Mốc: M4 | Cỡ: L | Mức: nên | Cần trước: D3-11
- **Vì sao:** mỗi GPU thiếu một vài thứ khác nhau. Làm sẵn khung và bài thử thì thêm máy mới chỉ là thêm dòng, không phải sửa lõi.
- **Làm:** mỗi mục là một tệp nhỏ có công tắc, chỉ nạp khi hồ sơ cần. Làm theo thứ tự số máy trong TST-01 thiếu:
  - `push_descriptor`: set tạm từ vòng nhớ theo khung. `nullDescriptor`: tài nguyên rỗng cho từng kiểu. `robustBufferAccess2`: kẹp chỉ số bằng cỡ bộ đệm.
  - Dual source blending và logic op: đọc màu đang có trong tile bằng `rasterization_order_attachment_access` hoặc input attachment, trộn trong shader. Không có cả hai thì báo không.
  - `shaderInt64`: tách cộng, trừ, nhân, dịch, so sánh thành cặp 32 bit. Atomic 64 bit không bù.
  - Màu viền tùy ý: vá phép lấy mẫu có viền, chỉ cho shader dùng sampler đó. Conditional rendering: đổi sang vẽ gián tiếp có số lượng 0 hoặc 1.
  - D24S8: thử so chiều sâu, đọc ngược 24 bit, độ dốc bias khi chạy bằng D32. Đoạn rộng: dựng hình chữ nhật từ đoạn trong shader, để sau.
  - Định dạng 16 bit (`B5G6R5`, `B5G5R5A1`, `B4G4R4A4`) và 64 bit: tra bảng, đổi thứ tự kênh bằng view.
  - Độ rộng subgroup: trên GPU rộng 16 hoặc đổi được, ép cỡ khi SM 6.6 đòi, còn lại để driver chọn.
- **Đạt khi:** với mỗi phần bù, chạy trên một GPU **có** tính năng thật, tắt tính năng đó, bật phần bù, và hình giống bản thật theo ngưỡng D3-08.

### D3-28 · D3DKMT và chia sẻ tài nguyên giữa tiến trình
Mốc: M4 | Cỡ: L | Mức: nên | Cần trước: D3-24, NT-01
- **Vì sao:** `d3d12core.dll` 3.2 nhập 14 hàm `D3DKMT*`. Overlay, phần mềm theo dõi và trình duyệt nhúng dùng thêm vài hàm. Bảng độ phủ của `gdi32` hiện thiếu 224 hàm loại này.
- **Làm:** tệp `engine/nt_kmt.c`, một lõi chung cho `gdi32` (`D3DKMT*`), `win32u` và `ntdll` kiểu `NtGdiDdDDI*`.
  - Nhóm VKD3D cần, làm thật: `CreateDevice`, `DestroyDevice`, `CloseAdapter`, `OpenAdapterFromLuid`, `ShareObjects`, `OpenResource2`, `OpenResourceFromNtHandle`, `OpenSyncObjectFromNtHandle`, `QueryResourceInfo` và bản handle NT, `DestroyAllocation`, `DestroyKeyedMutex`, `DestroySynchronizationObject`, `Escape`.
  - Nhóm chương trình hay gọi, làm thật: `OpenAdapterFromHdc`, `OpenAdapterFromGdiDisplayName`, `EnumAdapters2`, `EnumAdapters3`, `QueryAdapterInfo`, `QueryVideoMemoryInfo`, `WaitForVerticalBlankEvent`, `GetScanLine`, `QueryStatistics` (số từ sổ ngân sách), `CheckVidPnExclusiveOwnership`, `SetProcessSchedulingPriorityClass`.
  - Còn lại trả `STATUS_NOT_SUPPORTED`, ghi tên một lần.
  - `VK_KHR_external_memory_win32`, `external_semaphore_win32`, `external_fence_win32`: handle NT bọc fd thật của `opaque_fd` hoặc `AHardwareBuffer`, kèm thông tin ảnh (cỡ, định dạng, cờ) để tiến trình khác mở lại đúng. `DuplicateHandle` sang tiến trình khác gửi fd qua kênh của NT-01.
  - Keyed mutex: khóa có số chìa, dùng chung giữa tiến trình, kèm timeline semaphore để GPU cũng chờ đúng.
- **Đạt khi:** hai tiến trình cùng vẽ vào một texture chung có keyed mutex 10.000 lượt không sai điểm ảnh; bộ thử chia sẻ của VKD3D (`d3d12_dxvk_interop_device.c`, phần fence và tài nguyên chung) đạt; LUID khớp ở mọi đường hỏi.
- **Lùi:** driver không cho xuất `opaque_fd` cho ảnh thì chỉ hỗ trợ ảnh nằm trên `AHardwareBuffer`, và chỉ các định dạng nó có.

### D3-29 · Hàng đợi, nộp lệnh và fence
Mốc: M4 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-24
- **Vì sao:** D3D12 có ba loại hàng đợi. Nhiều GPU điện thoại chỉ có một họ hàng đợi; máy đo có một họ với hai hàng đợi. Mỗi lần nộp lại có giá cố định khoảng một lượt vào nhân hệ điều hành.
- **Làm:**
  - Nếu driver có ít hàng đợi hơn VKD3D xin, tạo hàng đợi ảo chia nhau một `VkQueue`, có khóa. Thứ tự giữa hai hàng đợi ảo phải theo semaphore, và một lượt chờ chưa được báo không được chặn hàng đợi kia: giữ nó trong danh sách tới khi giá trị timeline đã nộp.
  - Gộp các lần nộp liền nhau, cùng hàng đợi, không có chờ ở giữa. Giữ nguyên thứ tự báo hiệu. Luật gộp dời từ Prism kèm bài `test_submit_batch`. Không gộp quá điểm mà CPU sắp chờ.
  - Compute song song với đồ họa: đo trên từng máy, có máy hai hàng đợi vẫn chạy nối đuôi.
  - Chờ fence từ CPU: `vkWaitSemaphores` rồi báo sự kiện Windows. Một luồng chờ cho mỗi thiết bị, đo thời gian từ GPU xong tới lúc luồng game dậy.
  - GPU chạy quá lâu: chia lệnh lớn không được thì để driver quyết, ghi lần nộp gây ra.
- **Đạt khi:** `d3d12_sync.c` đạt trên máy một hàng đợi; bài hai hàng đợi chờ chéo nhau 100.000 lượt không treo; độ trễ báo tin trung vị dưới 100 micro giây trên nhân lớn.

### D3-30 · Thư viện riêng của hãng: NVAPI, AGS, DLSS, XeSS, FSR, Reflex
Mốc: M4 | Cỡ: S | Mức: bắt buộc | Cần trước: D3-24
- **Vì sao:** game dò các thư viện này lúc mở. Trả lời nửa vời làm game bật tính năng không chạy được rồi sập.
- **Làm:** luật chung là nói thật.
  - `nvapi64.dll`, `nvngx.dll`: không cung cấp, nạp trả lỗi "không tìm thấy". Tùy chọn DLSS trong game sẽ mờ đi. `amd_ags_x64.dll` do game mang theo chạy bình thường, nó tự thấy không có driver AMD.
  - FSR 1, 2, 3 và chèn khung FSR 3 là shader trong game, chạy được nếu driver đủ tính năng; đưa vào danh sách thử. FSR 4 và XeSS bản cho mọi GPU: để tự dò, chưa kiểm.
  - Reflex, Anti-Lag: báo không có. Nhịp và độ trễ do D3-14 và D3-19 lo.
  - Overlay móc vào `Present` bằng cách sửa mã hàm trong `dxgi.dll`: chạy được vì DXVK là mã x64 thật. JIT phải thấy mã bị sửa.
- **Đạt khi:** ba game có tùy chọn của cả ba hãng mở được, tùy chọn không có thật thì ẩn hoặc mờ, FSR bật được và so hình đạt.

### D3-31 · Bộ thử lớn: VKD3D-Proton, DXVK, Vulkan CTS
Mốc: M4 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-08, D3-24, TST-01
- **Vì sao:** dự án gốc đã có hàng trăm bài thử chính xác tới từng điểm ảnh. Chạy được chúng thì biết lỗi thuộc engine hay thuộc driver.
- **Làm:**
  - `d3d12.exe` của VKD3D-Proton (36 tệp nguồn bài thử trong bản 3.2): chạy từng bài một bằng `--list-tests`, mỗi bài một tiến trình, kết quả theo bảng: đạt, hỏng, bỏ qua, sập.
  - Chạy cùng bộ đó ở bản dựng Linux ARM64 gọi thẳng driver máy. Bài hỏng ở cả hai bên là lỗi driver; chỉ hỏng ở bản Windows là lỗi engine. Đây là cách tách lỗi quan trọng nhất của chương.
  - Demo và bài thử trong mã nguồn DXVK cho D3D8 tới D3D11 và DXGI. Bộ mẫu của DirectX SDK do người dùng tự tải.
  - Vulkan CTS: dựng `deqp-vk.exe` cho Windows x64, chạy một danh sách con khoảng vài nghìn bài: api, ánh xạ nhớ, đồng bộ, pipeline, định dạng BC, wsi. So với bản Android chạy thẳng.
  - Bản ghi kết quả theo phiên bản engine và driver; bài từng đạt mà hỏng thì chặn gộp mã.
- **Đạt khi:** số bài chỉ hỏng ở bản Windows bằng 0 trên máy đo với DXVK và VKD3D; danh sách bài hỏng do driver có lời giải thích hoặc dòng trong bảng lỗi.

## Nhóm D: hai phần bù nặng và Elden Ring

### D3-32 · Vertex và geometry chạy bằng compute
Mốc: M5 | Cỡ: XL | Mức: bắt buộc | Cần trước: D3-11, D3-25
- **Vì sao:** driver Mali đã đo không cho vertex shader ghi bộ nhớ, nên D3D11 và D3D12 dừng ở mức 11_0. Cùng một bộ máy này còn bù được stream output, geometry shader và tessellation cho GPU khác.
- **Làm:** `engine/vk_vscompute.c`, chỉ chạy cho pipeline cần tới. Các pipeline khác không đổi gì.
  - Nhận dạng: soi SPIR-V xem tầng trước rasterizer có ghi bộ đệm, ghi ảnh hoặc atomic không. Không có thì dùng pipeline thường.
  - Đổi mô-đun vertex thành compute: đầu vào đọc từ bộ đệm đỉnh bằng địa chỉ, tự giải mã định dạng; đầu ra ghi vào một bộ đệm đỉnh đã xử lý. Vertex shader mới chỉ đọc lại bộ đệm đó.
  - Đúng số lần chạy: phần cứng PC chạy mỗi đỉnh khác nhau ít nhất một lần, có dùng lại qua chỉ số. Chạy một lần cho mỗi chỉ số khác nhau trong lượt vẽ; ghi rõ rằng số lần gọi có thể khác Windows, điều D3D cho phép.
  - Vẽ gián tiếp: cấp bộ đệm theo trần, viết lại tham số bằng compute. Quá trần thì chia.
  - Compute phải nằm ngoài lượt vẽ: gom các lượt chuyển đổi lên trước lượt vẽ khi không có phụ thuộc, nếu có thì ngắt lượt vẽ, chấp nhận chậm.
  - Bước 2, geometry shader: trần số đỉnh ra, nén bằng tổng tiền tố hoặc để tam giác suy biến. Bước 3, stream output. Bước 4, tessellation: chỉ làm khi có máy trong danh sách cần.
- **Đạt khi:** các mẫu đã đạt trước đây với cặp shader viết tay (4.096 điểm ảnh, vẽ có chỉ số 16 bit, gián tiếp, base vertex) đạt với shader **bất kỳ** qua bộ đổi tự động; nhóm thử UAV ở vertex shader của VKD3D đạt; hồ sơ báo 11_1 là "bù có điều kiện".
- **Lùi:** chưa xong thì báo 11_1 chỉ khi người dùng bật cho ứng dụng đó, và pipeline cần tới sẽ báo lỗi kèm tên, không vẽ sai lặng lẽ.

### D3-33 · Tài nguyên chia ô bằng phần mềm
Mốc: M5 | Cỡ: XL | Mức: bắt buộc | Cần trước: D3-24, D3-32
- **Vì sao:** mức 12_0 đòi tài nguyên chia ô bậc 2. Driver máy đo không có sparse. Elden Ring xin mức 12_0 và thoát nếu bị từ chối [đo]. Ở Vigil PC, game chạy khi mức được ép còn bậc chia ô vẫn là 0, nên nhiều khả năng nó không dùng tới ô; điều này chưa kiểm trực tiếp.
- **Làm:** làm trong `vulkan-1.dll`, để VKD3D nguyên bản tự lên 12_0. Hai bậc:
  - Bậc a, cấp đủ: ảnh hoặc bộ đệm chia ô được cấp trọn bộ nhớ. `vkQueueBindSparse` ghi bảng ô: ô nào trỏ tới đâu trong heap. Gỡ ô thì xóa ô về 0. Hai ô cùng trỏ một chỗ trong heap (dùng chung) thì chép khi đổi chủ; ghi qua hai đường cùng lúc thì chưa đúng.
  - Kết quả đọc có báo "ô có mặt hay không" (`OpImageSparse*`): vá SPIR-V tra thêm một ảnh nhỏ ghi trạng thái ô. `MinLod`: kẹp trong shader khi driver thiếu.
  - Bậc b, đúng nghĩa: trang thật cho bộ đệm bằng bảng tra trong shader. Phần này dự án đã thử với một texture 256 x 256 đúng 196.608 trên 196.608 giá trị, chưa có nhiều heap, nhiều hàng đợi, lọc qua biên ô.
  - Báo một họ hàng đợi có khả năng gắn sparse, thứ tự gắn theo semaphore, cỡ ô chuẩn 64 KB theo từng định dạng, đuôi mip.
  - Bậc a tốn RAM bằng ảnh đầy đủ. Khi game đặt một ảnh ảo lớn hơn ngân sách thì trả lỗi hết nhớ, không giả vờ được.
- **Đạt khi:** `d3d12_sparse.c` đạt hết phần bậc 1 và bậc 2 trừ danh sách ngoại lệ có ghi lý do; EXE thử xin mức 12_0 với DLL nguyên bản nhận được thiết bị; Elden Ring qua màn tiêu đề và vào cảnh mà không cần DLL vá.
- **Lùi:** một lựa chọn cho từng ứng dụng, do người dùng bật, cho phép báo 12_0 khi ô chưa đủ. Lần đầu game thật sự tạo tài nguyên chia ô thì báo rõ. Lựa chọn này không nhận dạng theo tên game.

### D3-34 · Biên dịch nền, hâm nóng và đo giật
Mốc: M5 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-21
- **Vì sao:** Elden Ring tạo khoảng 5.900 pipeline đồ họa trong một lượt mở tới tiêu đề [đo]. Mỗi pipeline mới giữa lúc chơi là một lần khựng.
- **Làm:**
  - Đo trước: ghi mọi lần tạo pipeline có thời gian, luồng gọi, có đang trong khung hay không. "Giật do shader" là khung dài hơn gấp đôi trung vị và có lần tạo pipeline trên đường găng.
  - Danh sách pipeline: lưu mô-đun SPIR-V theo mã băm cùng trạng thái cần để tạo lại, tách khỏi mã nhị phân của driver. Lần mở sau tạo trước trên luồng nền ở nhân nhỏ và vừa, dừng khi game bắt đầu chiếm CPU.
  - Thư viện pipeline đồ họa (`graphics_pipeline_library`): bật khi driver có nội suy độc lập và qua bài thử tạo 500 pipeline; Vigil PC tắt nó trong chế độ tương thích, nên phải tìm nguyên nhân trước.
  - Không bỏ lượt vẽ khi pipeline chưa xong ở mặc định, vì đó là sai hình. Có thể đưa ra như lựa chọn cho người chơi, tắt sẵn, ghi rõ hậu quả.
  - Bộ nhớ: Vigil PC ghi nhớ tăng theo số pipeline; đo RAM của driver trên mỗi 1.000 pipeline và đưa vào ngân sách.
- **Đạt khi:** đi cùng một đường trong game lần thứ hai, số khung giật do shader bằng 0; mở game lần thứ hai không chậm hơn lần đầu.

### D3-35 · Elden Ring trên đường mới, đối chiếu với Prism
Mốc: M5 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-23, D3-32, D3-33, D3-34
- **Vì sao:** đây là game mốc của dự án và là game duy nhất có đủ số đo cũ để biết đường mới đúng hay sai.
- **Làm:**
  - Chạy ngoại tuyến, đúng cách Vigil PC đang chạy. Bảo vệ và chống gian lận: không đụng, không vượt; phần trực tuyến ghi là không hỗ trợ.
  - Bậc thang: tạo thiết bị, logo, tiêu đề, menu, nạp bản lưu, đứng yên trong cảnh mốc, đi 10 phút, 30 phút. Mỗi bậc có ảnh so với Vigil PC cùng chỗ.
  - Lập bảng phần bù mà game thật sự chạm tới: có dùng ô không, có ghi nhớ từ vertex shader không, định dạng BC nào, bao nhiêu descriptor mỗi khung. Bảng này quyết phần nào của D3-32 và D3-33 phải làm kỹ.
  - Đo bằng `tools/duonggang.py`: phần VKD3D, phần cửa Vulkan, phần driver, phần chờ. So với số cũ: `d3d12core` 8,9% và client Vulkan 3,3% CPU tiến trình game, luồng đồ họa riêng 43% một nhân [đo].
- **Đạt khi:** đứng yên trong cảnh mốc 30 phút không thoát, hình so với Vigil PC không khác quá ngưỡng ở 20 điểm chụp, và có bảng đo đủ bốn phần trên.

## Nhóm E: tốc độ GPU và bản ARM64

### D3-36 · Đồ thị khung: gộp lượt vẽ và nới rào chắn
Mốc: M6 | Cỡ: L | Mức: nên | Cần trước: D3-08, D3-29, SYN-01
- **Vì sao:** GPU điện thoại vẽ theo ô. Ngắt một lượt vẽ là ghi ô ra RAM rồi đọc lại. Mỗi khung trên máy đo có khoảng 2,6 ms GPU trống giữa hai việc [đo].
- **Làm:**
  - Prism nhìn được cả command buffer vì nó đến thành một gói. Nay phải tự có: khi bật, `vulkan-1.dll` ghi các lệnh `vkCmd*` vào một dải nhớ của luồng, tới `vkEndCommandBuffer` thì lập kế hoạch rồi phát cho driver. Chỉ bật cho command buffer có từ hai lượt vẽ trở lên, vì ghi hai lần có giá.
  - Phép gộp từ `render_plan.inc`: hai lượt cùng bộ ảnh đích, giữa chúng chỉ có lệnh đặt trạng thái hoặc rào chắn trên chính ảnh đích, thì nhập làm một; `store` rồi `load` thành giữ trong ô; ảnh không ai đọc nữa thì `DONT_CARE`.
  - Nới rào chắn: `ALL_COMMANDS` thành đúng tầng cần theo loại truy cập; bỏ chờ ở tầng đỉnh khi pipeline trước rasterizer không đọc ảnh. Mô-đun chưa soi được thì coi như có đọc.
  - VKD3D 3.x đã có phần hoãn xóa, hoãn bỏ và nối lượt vẽ cho GPU di động; đo xem nó đã làm bao nhiêu trước khi thêm. Phần nối giữa các lần nộp cần sổ khung.
  - Mỗi phép là một công tắc đổi được giữa hai khung, để nhạc trưởng thử.
- **Đạt khi:** phát lại đoạn thu của D3-08, thời gian GPU giảm ít nhất 3% và hình giống từng điểm; bộ thử VKD3D không thêm lỗi; lớp kiểm lỗi có phần đồng bộ không báo gì mới.
- **Lùi:** không đạt 3% trên hai GPU khác nhau thì giữ tắt.

### D3-37 · Giữ nén khung của GPU: AFBC, UBWC và tương tự
Mốc: M6 | Cỡ: M | Mức: nên | Cần trước: D3-08
- **Vì sao:** GPU nén ảnh đích để bớt băng thông RAM. Chỉ một cờ tạo ảnh thừa là mất nén.
- **Làm:**
  - Đo cờ nào làm mất nén trên từng GPU bằng một bài vẽ lấp đầy: `STORAGE`, `MUTABLE_FORMAT` không kèm danh sách định dạng, `ALIAS`, `SPARSE`, chia sẻ ra ngoài, mẫu 64 bit. Dùng `VK_EXT_image_compression_control` để hỏi khi có.
  - Tạo ảnh ít cờ hơn khi chứng minh được là không cần: thêm `VkImageFormatListCreateInfo` cho ảnh đổi được UNORM và SRGB; không tự bỏ `STORAGE` mà game khai báo, chỉ ghi lại để biết.
  - Bộ trình riêng xin `AHardwareBuffer` có nén khi màn hình đọc được.
  - Sắp chỗ đặt ảnh đích trong heap theo căn lề nén mà driver đòi.
- **Đạt khi:** với mỗi GPU trong dàn, có bảng cờ nào mất nén; trên đoạn thu, băng thông đọc ghi RAM của GPU giảm hoặc giữ nguyên, hình giống từng điểm.

### D3-38 · DXVK và VKD3D-Proton bản ARM64
Mốc: M6 | Cỡ: XL | Mức: nên | Cần trước: D3-31, D3-35
- **Vì sao:** VKD3D chiếm 8,9% CPU tiến trình game khi chạy dịch [đo]. Bản ARM64 bớt được một phần. Bản dịch vẫn là đường chính và là chuẩn đúng sai.
- **Làm:** hai cách dựng, thử cách rẻ trước, mã nguồn DXVK và VKD3D không sửa.
  - Cách 1, thư viện ELF ARM64: cả hai dự án có đường dựng cho Linux. Bảng hàm COM khi đó trỏ tới mã ARM64. Vì địa chỉ khách và địa chỉ máy là một, mã Windows `call [bảng + n]` sẽ nhảy tới một địa chỉ nằm trong thư viện ARM64. Vòng chạy nhận ra vùng đó và đổi quy ước gọi tại chỗ, không cần đối tượng bọc.
  - Tham số toàn số nguyên và con trỏ đổi được bằng một mẩu chung. Ngoại lệ phải có bảng sinh từ tệp IDL: tham số số thực (`ClearDepthStencilView`, `OMSetDepthBounds`), struct truyền bằng giá trị trên 8 byte, và hàm trả struct (`GetDesc`, `GetCPUDescriptorHandleForHeapStart`): Windows đưa con trỏ kết quả ở RDX, ARM64 đưa ở x8.
  - Chiều ngược: DXVK gọi `AddRef`, `Release` hoặc callback của đối tượng do game cấp (`ID3DInclude`, dữ liệu riêng, thông báo hủy). Trang mã x86 không có quyền chạy, nên bẫy tín hiệu bắt được và chuyển sang `guest_call`; chỗ gọi nhiều thì bọc sẵn.
  - Cách 2, DLL ARM64 kiểu Windows (VKD3D 3.2 đã có tệp dựng arm64x). Gần bản gốc hơn, có đủ sự kiện và cửa sổ Win32. Vướng: mã Windows ARM64 dùng x18 làm con trỏ TEB, còn Android có thể dùng x18 cho ngăn xếp bảo vệ, nên mọi lần qua lại phải đổi x18; và mọi hàm nhập phải có cửa đi ngược từ ARM64 vào hàm C của engine.
  - Hậu quả phải chấp nhận: overlay móc vào mã `dxgi.dll` không chạy với bản ARM64. Bắt lỗi SEH ném xuyên qua thư viện cũng không được.
- **Đạt khi:** có hai cổng. Cổng mở: chỉ bắt đầu khi `duonggang.py` cho thấy `d3d11.dll`, `d3d12core.dll` và cửa Vulkan chiếm từ 5% đường găng ở ít nhất hai game. Cổng giữ: bộ thử D3-31 không thêm lỗi nào và khung ngắn đi ít nhất 3% ở cả hai game, đo A B B A.
- **Lùi:** không đạt cổng thì dừng, ghi số đo, không giữ mã nửa chừng. Đạt thì vẫn chọn được bản dịch cho từng ứng dụng.

## Nhóm F: bề rộng

### D3-39 · Vulkan cho chương trình 32 bit
Mốc: M7 | Cỡ: L | Mức: bắt buộc | Cần trước: D3-04, D3-15
- **Vì sao:** phần lớn game D3D9 và cũ hơn là 32 bit. Con trỏ 4 byte nên bố cục struct khác, hết cảnh dùng chung vùng nhớ.
- **Làm:**
  - `vkgen.py` sinh thêm hàm đổi struct 32 sang 64 bit hai chiều cho mọi struct có con trỏ, `size_t` hoặc handle điều phối, đi hết chuỗi `pNext`, cấp từ vùng tạm của luồng. `_Static_assert` cho cả hai bố cục.
  - Handle điều phối: bảng số 32 bit sang con trỏ thật. Handle thường vẫn 64 bit, nhưng căn lề 4 hay 8 theo quy ước i386 của Windows phải lấy từ trình biên dịch, không đoán.
  - `vkMapMemory` phải nằm dưới 4 GB: ưu tiên `VK_EXT_map_memory_placed`. Không có thì cấp bằng fd (`AHardwareBuffer` hoặc dma-buf) rồi tự ánh xạ xuống thấp; không có nữa thì `external_memory_host` trên vùng thấp. Cách của Prism dùng lại được ở bước này.
  - Không gian địa chỉ 2 tới 4 GB dễ hết: DXVK tự ánh xạ và gỡ ánh xạ cho 32 bit; đưa số địa chỉ trống vào HUD gỡ lỗi.
- **Đạt khi:** `vkinfo32.exe` cho cùng kết quả với bản 64 bit; bộ mẫu D3D9 dựng 32 bit so hình đạt; nạp 1,5 GB texture trong tiến trình 32 bit không hết địa chỉ.

### D3-40 · DirectDraw và Direct3D 1 tới 7
Mốc: M7 | Cỡ: L | Mức: nên | Cần trước: D3-39
- **Vì sao:** game thập niên 1990 và đầu 2000, nhiều game chiến thuật 2D.
- **Làm:** `ddraw.dll` có 20 hàm xuất, phần nặng nằm trong các giao diện COM.
  - So ba lựa chọn bằng cùng 10 game: D7VK (DirectDraw và Direct3D cũ đi trên D3D9 của DXVK, Vigil PC đang có bản 1.11, 32 bit), cnc-ddraw (2D, Vigil PC có bản 6.6), và một bản tự viết chỉ cho 2D vẽ vào mặt của `nt_gdi.c`. Giấy phép từng dự án phải đọc lại trước khi phát kèm. dgVoodoo2 là mã đóng: người dùng tự đặt cạnh EXE thì chạy, engine không phát kèm.
  - Đề xuất: D7VK cho game có Direct3D, bản 2D tự viết cho game chỉ có DirectDraw. Nhận dạng theo giao diện game xin, không theo tên.
  - Trường hợp khó của 2D: bảng màu 8 bit đổi liên tục, khóa mặt chính rồi ghi thẳng, chế độ 640x480 16 bit, `WaitForVerticalBlank`, `Blt` chồng nhau, khóa màu, GDI vẽ lên cùng mặt.
  - Chế độ màn hình cũ dùng D3-13. Tốc độ: game cũ chạy theo tốc độ máy thì cần trần khung.
- **Đạt khi:** 10 game trong danh sách vào được màn chơi, màu và nhịp đúng, chuyển qua lại cửa sổ không hỏng bảng màu.

### D3-41 · OpenGL và WGL
Mốc: M7 | Cỡ: XL | Mức: nên | Cần trước: D3-18
- **Vì sao:** Minecraft Java, trình giả lập, phần mềm dựng hình và nhiều game độc lập dùng OpenGL. `opengl32.dll` thiếu cả 368 hàm.
- **Làm:** hai phần tách rời.
  - Phần WGL tự viết, `engine/nt_wgl.c`: `ChoosePixelFormat`, `DescribePixelFormat`, `SetPixelFormat`, `wglCreateContext`, `wglMakeCurrent`, `wglShareLists`, `SwapBuffers`, `wglGetProcAddress`, `WGL_ARB_pixel_format`, `WGL_ARB_create_context(_profile)`, `WGL_EXT_swap_control`, `WGL_ARB_pbuffer`. Danh sách định dạng điểm ảnh sinh từ khả năng thật: RGBA8, RGB10A2, RGBA16F, chiều sâu 24 với 32, stencil 8, MSAA. Một ngữ cảnh trên mỗi luồng; định dạng của cửa sổ chỉ đặt được một lần.
  - Hàm `gl*` sinh từ `gl.xml` của Khronos theo cách của D3-01. Con trỏ nhớ từ `glMapBuffer` theo luật D3-04.
  - Phần dịch OpenGL xuống GPU: ứng viên chính là Zink (OpenGL chạy trên Vulkan, giấy phép MIT), dựng thành thư viện ARM64 riêng, không sửa. Ứng viên phụ: bộ dịch sang GLES cho máy thiếu tính năng Vulkan. Vigil PC đang kèm Zink 22.2.5.
  - Luật hiện nay cấm chép mã Mesa. Dùng Zink như một thư viện nguyên bản là việc khác, nhưng cần chủ dự án đồng ý rõ trước khi làm.
  - Trộn GDI và OpenGL trong một cửa sổ, hai cửa sổ một ngữ cảnh, đồng bộ nhịp 0 và 1.
- **Đạt khi:** bài WGL tự viết so với nhật ký Windows; `glxgears` bản Windows, một trình duyệt cảnh glTF và Minecraft Java chạy đúng hình; OpenGL báo tối thiểu 3.3 trên máy đo.
- **Lùi:** chưa có quyết định về Zink thì `opengl32` chỉ báo OpenGL 1.1 phần mềm, đủ cho hộp thoại và công cụ nhỏ.

### D3-42 · Direct2D
Mốc: M7 | Cỡ: XL | Mức: nên | Cần trước: D3-07, D3-43
- **Vì sao:** trình khởi chạy, bộ cài mới và phần mềm văn phòng nhẹ vẽ giao diện bằng Direct2D. `d2d1.dll` chưa có hàm nào.
- **Làm:** viết từ tài liệu công khai, trên khung COM `engine/com.h`.
  - Lõi vẽ: hình học chia thành tam giác (đường Bezier, cung, nét có mối nối, kiểu đầu nét, nét đứt), khử răng cưa bằng độ phủ. Bản đầu vẽ bằng CPU nhiều luồng, dùng chung với GDI+; bản sau dùng D3D11.
  - Đích vẽ: `CreateHwndRenderTarget`, `CreateDCRenderTarget`, `CreateDxgiSurfaceRenderTarget`, `ID2D1DeviceContext` vẽ vào ảnh DXGI. Khung CPU chép lên texture.
  - Cọ: màu đặc, dốc thẳng, dốc tròn, ảnh. Lớp, cắt, độ mờ, ảnh đầu vào từ WIC.
  - Hiệu ứng: chỉ vài loại hay gặp (mờ Gauss, ma trận màu, phóng, bóng đổ, trộn). Hiệu ứng tự viết của ứng dụng: trả "chưa hỗ trợ".
  - Sáu hàm toán xuất (`SinCos`, `MakeRotateMatrix`...) viết ngay, nhỏ.
- **Đạt khi:** 60 cảnh mẫu so với ảnh chụp Windows, khác không quá ngưỡng khử răng cưa; ba trình khởi chạy trong danh sách hiện đủ giao diện.

### D3-43 · DirectWrite
Mốc: M7 | Cỡ: L | Mức: nên | Cần trước: GUI-01
- **Vì sao:** Direct2D, trình duyệt nhúng và nhiều engine game hỏi `dwrite.dll` để liệt kê phông và lấy hình chữ. Nó chỉ xuất một hàm nhưng sau đó là vài chục giao diện.
- **Làm:** dùng chung bộ đọc phông và vẽ chữ mà chương 4 làm cho GDI, không viết bộ thứ hai.
  - Tập phông hệ thống, họ phông, tệp phông riêng, phông nạp từ bộ nhớ, thay phông cho chữ thiếu (`IDWriteFontFallback`), tiếng Việt có dấu tổ hợp.
  - `IDWriteTextLayout`: ngắt dòng, căn lề, đo dòng, trỏ chuột vào chữ. `GetGlyphs` và `GetGlyphPlacements` cho chữ phức tạp dùng cùng bộ xếp chữ với `usp10`.
  - `CreateGlyphRunAnalysis`, `GetGlyphRunOutline`: ảnh độ phủ cho xám và ClearType.
  - Giao diện bản mới (`IDWriteFactory2` trở lên): trả `E_NOINTERFACE` cho phần chưa làm, để chương trình lùi về bản cũ.
- **Đạt khi:** đo bề rộng 1.000 chuỗi trong 5 phông lệch dưới 1% so với Windows; một ứng dụng có trình duyệt nhúng hiện chữ đúng.

### D3-44 · DirectComposition và phần ghép cửa sổ tối thiểu
Mốc: M7 | Cỡ: M | Mức: nên | Cần trước: D3-18, D3-28
- **Vì sao:** trình duyệt nhúng, ứng dụng cửa hàng và vài game tạo swapchain bằng `CreateSwapChainForComposition` rồi gắn qua `dcomp.dll`.
- **Làm:**
  - `DCompositionCreateDevice`, `2`, `3`; đích theo HWND; cây hình có vị trí, độ lệch, cắt, phóng, độ mờ; `Commit` áp cả cây một lần. Mỗi hình có swapchain là một `ASurfaceControl`, `Commit` là một giao dịch.
  - `DCompositionCreateSurfaceHandle` và swapchain qua handle, để tiến trình GPU của trình duyệt vẽ cho tiến trình khác, dựa vào D3-28.
  - Hoạt ảnh: tính bằng CPU theo nhịp quét. Hiệu ứng 3D và bộ lọc: chưa hỗ trợ, trả mã đúng.
  - `dwmapi`: các hàm đang trả hằng số mà ảnh hưởng tới hình (thời gian ghép, ảnh thu nhỏ, mở khung vào vùng client) nối vào cùng cây này.
- **Đạt khi:** một ứng dụng dựng trên trình duyệt nhúng chạy với tăng tốc GPU, cuộn và đổi cỡ đúng hình; bài hai tiến trình chung một mặt vẽ chạy 10 phút.
- **Lùi:** không báo DirectComposition thì đa số trình duyệt nhúng tự lùi về vẽ thường.

### D3-45 · HDR và không gian màu
Mốc: M7 | Cỡ: M | Mức: sau | Cần trước: D3-13, D3-18
- **Vì sao:** nhiều điện thoại có màn hình HDR và nhiều game PC có HDR10 hoặc scRGB. Không có thì game vẫn chơi được bằng SDR.
- **Làm:**
  - Hỏi khả năng HDR của màn hình qua Android, dựng EDID có khối HDR tương ứng, để `IDXGIOutput6::GetDesc1` của DXVK trả đúng độ sáng. Màn hình SDR thì không báo gì.
  - Đổi `VkColorSpaceKHR` sang dataspace của `ASurfaceTransaction`; ảnh RGB10A2 cho HDR10, RGBA16F cho scRGB; gửi `VK_EXT_hdr_metadata` xuống hệ thống.
  - Giao diện SDR nằm trên hình HDR: đặt độ sáng trắng của lớp SDR hợp lý.
  - Tắt mặc định, vì HDR làm máy nóng hơn.
- **Đạt khi:** ảnh thử thang độ sáng hiện đúng bậc trên một máy HDR, chụp số liệu lớp hiển thị cho đúng dataspace; máy SDR không thấy tùy chọn HDR trong game.

## Bảng soát sót

| Nhóm | Việc lo |
|---|---|
| `vulkan-1.dll`: bảng hàm, con trỏ hàm, handle, struct, callback, `pNext` | D3-01, D3-02 |
| Trạng thái số thực, thanh ghi, tín hiệu khi vào driver | D3-03 |
| `vkMapMemory`, loại nhớ, lệnh có khóa trên nhớ GPU, đọc ngược | D3-04 |
| Win32 surface, swapchain, mất surface khi xuống nền | D3-05, D3-18 |
| External memory, semaphore, fence kiểu win32, keyed mutex | D3-28 |
| Giá mỗi lời gọi từ mã đã dịch | D3-09 |
| Báo tính năng, bài thử nhanh, báo cáo cho người chơi | D3-06 |
| Lỗi driver Mali, Adreno, Xclipse, PowerVR; Turnip | D3-12 |
| BC, clip và cull distance, khung dây, cắt chiều sâu, định dạng scaled | D3-10, D3-11 |
| Divisor, texel buffer | D3-25 |
| Descriptor indexing, mutable, buffer, heap | D3-26 |
| `robustness2`, null descriptor, push descriptor, dual source, logic op, border color, conditional rendering, D24S8, đoạn rộng, số nguyên 64 bit, định dạng 16 và 64 bit | D3-27 |
| Geometry shader, tessellation, stream output, ghi nhớ từ vertex shader | D3-32 |
| Tài nguyên chia ô D3D11.2 và D3D12 | D3-33 |
| `graphics_pipeline_library`, trạng thái động, cache, giật | D3-21, D3-34 |
| `d3d8`, `d3d9`, D3D9Ex | D3-15 |
| `d3d10`, `d3d10_1`, `d3d10core`, Effects | D3-16, D3-07 |
| `d3d11`, `dxgi` | D3-07, D3-13, D3-14 |
| `d3d12`, `d3d12core`, Agility SDK, D3D11On12 | D3-24. D3D11On12 theo khả năng của DXVK và VKD3D, chưa kiểm |
| `D3DKMT*`, `NtGdiDdDDI*` | D3-28 |
| `d3dcompiler_43`, `47`, `d3dx9`, `d3dx10`, `d3dx11`, `dxcompiler`, `dxil` | D3-17 |
| `ddraw`, D3D1 tới D3D7, `dgVoodoo2` | D3-40 |
| `opengl32`, WGL, `glu32` | D3-41. `glu32`: vài hàm nhỏ, làm cùng việc này |
| `d2d1`, `dwrite`, `dcomp`, `dwmapi` phần hình | D3-42, D3-43, D3-44 |
| `dxva2`, `ID3D11VideoDevice`, phim vào texture | D3-22. Giải mã, Media Foundation và DirectShow: chương 4 |
| `gdiplus`, GDI, con trỏ chuột, phông chữ | Chương 4 (nền là GUI-01) |
| NVAPI, AGS, DLSS, XeSS, FSR, Reflex | D3-30 |
| Nhịp, tần số quét, xoay, HUD, chụp, HDR | D3-19, D3-20, D3-45 |
| Hàng đợi, nộp lệnh, fence | D3-29 |
| Lượt vẽ, rào chắn, nén khung | D3-36, D3-37 |
| Bộ nhớ GPU 8, 12, 16 GB | D3-23 |
| 32 bit | D3-39 |
| So hình, lớp kiểm lỗi, bộ thử VKD3D, DXVK, CTS | D3-08, D3-31 |
| Bản ARM64 của DXVK và VKD3D | D3-38 |
| Dò tia bằng pipeline, mesh shader, sampler feedback, work graph, atomic 64 bit | Không làm phần bù. Máy nào driver có thì đi thẳng qua VKD3D; máy không có thì báo không |
| Glide, S3 Metal, Mantle | Không làm. Quá ít chương trình; người dùng đặt thư viện chuyển đổi cạnh EXE thì nó chạy như DLL thường |
| CUDA, OptiX, PhysX trên GPU, OpenCL | Không làm trong chương này. Phần cứng NVIDIA không có trên điện thoại; OpenCL xét lại khi có phần mềm trong danh sách cần |
| Kính thực tế ảo (OpenXR, OpenVR) | Không làm. Không có thiết bị đích |
| Nhiều GPU, nhiều màn hình | Không làm. Báo một GPU, một màn hình |
| Driver chế độ nhân, PIX, công cụ gỡ lỗi của hãng | Không làm. Dùng lớp kiểm lỗi và GFXReconstruct |
| Chống gian lận, bảo vệ bản quyền gắn vào GPU | Không hỗ trợ, không vượt, không giả mạo |

## Điều cần chủ dự án quyết

1. Bản vá nhỏ cho VKD3D-Proton có được phép không, nếu phần bù ở `vulkan-1.dll` không đủ (D3-25).
2. Có được dùng Zink như thư viện nguyên bản không (D3-41).
3. Khi máy không có `d3dcompiler` thật, có được dùng một trình biên dịch HLSL mở của bên thứ ba không (D3-17).
4. Có cho lựa chọn báo mức 12_0 khi tài nguyên chia ô chưa đủ không, do người dùng tự bật (D3-33).
