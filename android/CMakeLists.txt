# Dịch Vigil Engine cho Android. Gọi bằng Android Studio, hoặc bằng cmake của NDK (xem README.md).
#   libvigilengine.so   nạp vào tiến trình :engine của app
#   libvigilrun.so      bản chạy dòng lệnh, đuôi .so chỉ để bộ cài giải nén nó cùng thư viện. adb shell cũng dùng bản này
#   vigil-probe         dò khả năng của máy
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
file(GLOB SOURCES CONFIGURE_DEPENDS ${ENGINE}/*.c)

add_library(engine OBJECT ${SOURCES} ${CORE}/nhip.c screen_android.c bionic.c)
set_source_files_properties(${ENGINE}/main.c PROPERTIES COMPILE_DEFINITIONS "main=vigil_main")
target_include_directories(engine PUBLIC ${ENGINE} ${CORE} ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
# -ffp-contract=off: gộp nhân với cộng thành một lệnh thì kết quả số thực khác x86.
# -fno-strict-aliasing: engine đọc bộ nhớ của chương trình qua đủ loại con trỏ.
target_compile_options(engine PUBLIC -std=gnu11 -O2 -g -Wall -Wextra -ffp-contract=off -fno-strict-aliasing -fvisibility=hidden -ffunction-sections -fdata-sections)

# Trang 16 KB: Google Play đòi cho app nhắm Android 15, và máy dùng nhân 16 KB không nạp được tệp căn 4 KB
set(LINK -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 -Wl,-z,relro,-z,now -Wl,--no-undefined -Wl,--gc-sections -Wl,--build-id=sha1)

add_library(vigilengine SHARED vigil_android.c)
target_link_libraries(vigilengine PRIVATE engine android log m dl)
target_link_options(vigilengine PRIVATE ${LINK} -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/vigil.map)
set_target_properties(vigilengine PROPERTIES LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/vigil.map)

add_executable(vigilrun run_main.c)
target_link_libraries(vigilrun PRIVATE engine android m dl)
target_link_options(vigilrun PRIVATE ${LINK} -pie)
set_target_properties(vigilrun PROPERTIES OUTPUT_NAME vigilrun PREFIX lib SUFFIX .so)

add_executable(vigil-probe probe.c)
target_link_options(vigil-probe PRIVATE ${LINK} -pie)

if(CMAKE_LIBRARY_OUTPUT_DIRECTORY) # Android Studio chỉ đóng gói những gì nằm ở đây
    set_target_properties(vigilrun PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY})
endif()
