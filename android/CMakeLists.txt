# Dịch Vigil Engine cho Android. Gọi bằng Android Studio, hoặc bằng cmake của NDK (xem README.md).
#   libvigilengine.so   nạp vào tiến trình :engine của app
#   libvigilrun.so      bản chạy dòng lệnh, chỉ vài KB và mở libvigilengine.so nằm cạnh nó, đuôi .so chỉ để bộ cài giải nén nó cùng thư viện. adb shell cũng dùng bản này
#   vigil-probe         dò khả năng của máy; trong APK tên là libvigilprobe.so
cmake_minimum_required(VERSION 3.22.1)
project(vigilengine C)

if(ANDROID AND NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "Engine chỉ có bản arm64-v8a")
endif()
if(ANDROID AND ANDROID_PLATFORM_LEVEL LESS 29)
    message(FATAL_ERROR "Cần API 29 trở lên: dưới mức đó mỗi biến __thread là một lời gọi hàm có thể cấp bộ nhớ, không dùng được trong signal handler")
endif()
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(ENGINE ${CMAKE_CURRENT_SOURCE_DIR}/../engine)
set(CORE ${CMAKE_CURRENT_SOURCE_DIR}/../core)

# Chỉ app đo nạp thư viện này, không kéo Vulkan vào tiến trình game.
if(ANDROID)
    add_library(vigilnpu SHARED ${ENGINE}/npu.c npu_jni.c)
    target_include_directories(vigilnpu PRIVATE ${ENGINE})
    target_compile_options(vigilnpu PRIVATE -std=gnu11 -O2 -Wall -Wextra -fvisibility=hidden)
    target_link_libraries(vigilnpu PRIVATE android vulkan dl m)
    target_link_options(vigilnpu PRIVATE -Wl,-z,max-page-size=16384)
endif()

# Danh sách tệp lấy thẳng từ engine/Makefile, để hai nơi không bao giờ lệch nhau (vài tệp .c chỉ là phần được #include của tệp khác)
file(READ ${ENGINE}/Makefile MK)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ENGINE}/Makefile)
string(REPLACE "\\\r\n" " " MK "${MK}")
string(REPLACE "\\\n" " " MK "${MK}")
if(NOT MK MATCHES "\nSRC[ \t]*=([^\n]*)")
    message(FATAL_ERROR "Không đọc được dòng SRC trong engine/Makefile")
endif()
set(SRC_LINE "${CMAKE_MATCH_1}")
string(REGEX MATCHALL "\\$\\(wildcard [^)]*\\)" WILD "${SRC_LINE}")
string(REGEX REPLACE "\\$\\(basename .*" "" PLAIN "${SRC_LINE}")
set(SOURCES)
separate_arguments(PLAIN UNIX_COMMAND "${PLAIN}")
foreach(n ${PLAIN})
    list(APPEND SOURCES ${ENGINE}/${n}.c)
endforeach()
foreach(w ${WILD})
    string(REGEX REPLACE "\\$\\(wildcard (.*)\\)" "\\1" w "${w}")
    separate_arguments(w UNIX_COMMAND "${w}")
    foreach(p ${w})
        file(GLOB found CONFIGURE_DEPENDS ${ENGINE}/${p})
        list(APPEND SOURCES ${found})
    endforeach()
endforeach()
list(REMOVE_DUPLICATES SOURCES)
list(LENGTH SOURCES COUNT)
if(COUNT LESS 30)
    message(FATAL_ERROR "Chỉ thấy ${COUNT} tệp trong engine/Makefile: dòng SRC đã đổi cách viết")
endif()
message(STATUS "Vigil Engine: ${COUNT} tệp C")

add_library(engine OBJECT ${SOURCES} ${CORE}/nhip.c screen_android.c bionic.c hieu_nang.c chuyen_man.c)
# Reinstalling the same translator changes the .so timestamp. Key the SPIR-V
# cache by the compiler inputs, ABI and toolchain instead of the install date.
file(GLOB shader_inputs CONFIGURE_DEPENDS
    "${ENGINE}/d3d*.c" "${ENGINE}/d3d*.h" "${ENGINE}/d3d*.inc"
    "${ENGINE}/nt_d3d*.c" "${ENGINE}/nt_shader*.h" "${ENGINE}/vg.h"
    "${ENGINE}/toi_uu.h" "${CMAKE_CURRENT_SOURCE_DIR}/khronos/spirv*.h")
set(shader_id "spv-v1|${CMAKE_C_COMPILER_ID}|${CMAKE_C_COMPILER_VERSION}|${ANDROID_ABI}")
foreach(input IN LISTS shader_inputs)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${input}")
    file(SHA256 "${input}" digest)
    string(APPEND shader_id "|${digest}")
endforeach()
string(SHA256 shader_id "${shader_id}")
string(SUBSTRING "${shader_id}" 0 16 shader_id)
set_property(SOURCE ${ENGINE}/d3d_vk.c APPEND PROPERTY COMPILE_DEFINITIONS
    "VIGIL_SHADER_BUILD=0x${shader_id}ULL")
set_source_files_properties(${ENGINE}/main.c PROPERTIES COMPILE_DEFINITIONS "main=vigil_main")
set_source_files_properties(screen_android.c bionic.c hieu_nang.c chuyen_man.c vigil_android.c PROPERTIES COMPILE_DEFINITIONS VG_PLAIN_MALLOC) # bộ nhớ của app không bao giờ nằm trong vùng 32 bit của chương trình
# Match the per-object service bindings in engine/Makefile. Keep native_stub
# unchanged in nt_dichvu.c so its wrappers call the original dispatcher.
set_source_files_properties(${ENGINE}/pe.c PROPERTIES COMPILE_DEFINITIONS "native_stub=svc_native_stub")
set_source_files_properties(${ENGINE}/nt_dichvu.c PROPERTIES COMPILE_DEFINITIONS VIGIL_SVC_BACKENDS)
set_source_files_properties(${ENGINE}/nt_crt.c PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/bionic.h")
# Đầu tệp chuẩn của Khronos đi kèm: NDK không có spirv.h, và bản vulkan_core.h trong NDK có thể cũ hơn bản engine dùng
target_include_directories(engine SYSTEM BEFORE PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/khronos)
target_include_directories(engine PUBLIC ${ENGINE} ${CORE} ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
# -ffp-contract=off: gộp nhân với cộng thành một lệnh thì kết quả số thực khác x86.
# -fno-strict-aliasing: engine đọc bộ nhớ của chương trình qua đủ loại con trỏ.
target_compile_options(engine PUBLIC -std=gnu11 -O2 -g -Wall -Wextra -ffp-contract=off -fno-strict-aliasing -fvisibility=hidden -ffunction-sections -fdata-sections)

# Trang 16 KB: Google Play đòi cho app nhắm Android 15, và máy dùng nhân 16 KB không nạp được tệp căn 4 KB
set(LINK -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 -Wl,-z,relro,-z,now -Wl,--no-undefined -Wl,--gc-sections -Wl,--build-id=sha1)
if(ANDROID) # bảng định vị nén, máy từ Android 9 đọc được
    list(APPEND LINK -Wl,--pack-dyn-relocs=relr -Wl,--use-android-relr-tags)
endif()
set(WRAP -Wl,--wrap=syscall -Wl,--wrap=_exit -Wl,--wrap=fork -Wl,--wrap=frame_present) # hieu_nang.c đếm khung, bionic.c thay memfd_create trên máy chặn nó, chuyen_man.c giữ app lại khi game con còn chạy

if(ANDROID AND CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_sources(engine PRIVATE qa_usb.c)
    set_property(SOURCE ${ENGINE}/main.c ${ENGINE}/nt_core.c APPEND PROPERTY COMPILE_DEFINITIONS VIGIL_QA_USB)
    list(APPEND WRAP -Wl,--wrap=read,--wrap=pread,--wrap=preadv,--wrap=mmap,--wrap=sendfile,--wrap=fopen)
endif()

add_library(vigilengine SHARED vigil_android.c)
target_link_libraries(vigilengine PRIVATE engine android log m dl)
target_link_options(vigilengine PRIVATE ${LINK} ${WRAP} -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/vigil.map)
set_target_properties(vigilengine PROPERTIES LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/vigil.map)

add_executable(vigilrun run_main.c)
target_link_libraries(vigilrun PRIVATE vigilengine dl)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/run.rsp "--enable-new-dtags -rpath=$ORIGIN\n") # tìm thư viện ngay cạnh mình. Để trong tệp vì ninja và shell đều đổi dấu $
target_link_options(vigilrun PRIVATE ${LINK} -pie -Wl,@${CMAKE_CURRENT_BINARY_DIR}/run.rsp)
set_target_properties(vigilrun PROPERTIES OUTPUT_NAME vigilrun PREFIX lib SUFFIX .so)

add_executable(vigil-probe probe.c)
target_link_options(vigil-probe PRIVATE ${LINK} -pie)

if(CMAKE_LIBRARY_OUTPUT_DIRECTORY) # Android Studio chỉ đóng gói lib*.so nằm ở đây
    set_target_properties(vigilrun PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY})
    set_target_properties(vigil-probe PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY} OUTPUT_NAME vigilprobe PREFIX lib SUFFIX .so)
endif()
