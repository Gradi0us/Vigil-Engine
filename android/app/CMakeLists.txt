cmake_minimum_required(VERSION 3.22.1)
project(vigilapp C)
add_subdirectory(.. native)

# Chỉ bản nhúng Android dùng kênh sự kiện, giữ nguyên trình chạy dòng lệnh.
set(base "${CMAKE_CURRENT_SOURCE_DIR}/..")
set_property(SOURCE "${base}/hieu_nang.c" TARGET_DIRECTORY engine APPEND PROPERTY
    COMPILE_DEFINITIONS __wrap_frame_present=app_present)
set_property(SOURCE "${base}/chuyen_man.c" TARGET_DIRECTORY engine APPEND PROPERTY
    COMPILE_DEFINITIONS __real__exit=app_exit)
target_link_options(vigilengine PRIVATE -Wl,--wrap=vigil_frame_shown)

# log_open là hàm static. Chỉ thay điểm gọi trong bản dịch ở thư mục dựng.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${base}/vigil_android.c")
file(READ "${base}/vigil_android.c" bridge)
set(call "log_open(s->log, s->tmp, s->line, s->who);")
string(FIND "${bridge}" "${call}" pos)
if(pos LESS 0)
    message(FATAL_ERROR "VigilStart log hook changed")
endif()
string(REPLACE "${call}" "if (!app_session(s->log)) ${call}" bridge "${bridge}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bridge.c"
    CONTENT "int app_session(const char *);
${bridge}" @ONLY)
set_property(TARGET vigilengine PROPERTY SOURCES
    "${CMAKE_CURRENT_BINARY_DIR}/bridge.c" "${CMAKE_CURRENT_SOURCE_DIR}/session.c")
target_compile_definitions(vigilengine PRIVATE VG_PLAIN_MALLOC)
