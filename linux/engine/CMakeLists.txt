cmake_minimum_required(VERSION 3.22)
project(osmium_linux_engine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# linux/engine -> 仓库根
get_filename_component(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(MOBILE "${REPO}/mobile/android/app/src/main/cpp")
set(MBEDTLS "${REPO}/mobile/third_party/mbedtls")
if(NOT EXISTS "${MBEDTLS}/CMakeLists.txt")
    message(FATAL_ERROR "Run git submodule update --init --recursive from the repository root")
endif()

# mbedtls / opus：照 mac/macos/engine/CMakeLists.txt 的用法（静态、EXCLUDE_FROM_ALL）
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
add_subdirectory("${MBEDTLS}" mbedtls EXCLUDE_FROM_ALL)
add_subdirectory("${REPO}/native/deps/opus" opus EXCLUDE_FROM_ALL)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PIPEWIRE REQUIRED libpipewire-0.3)
pkg_check_modules(DBUS REQUIRED dbus-1)
pkg_check_modules(LIBPULSE REQUIRED libpulse libpulse-simple)
pkg_check_modules(LIBAVCODEC REQUIRED libavcodec)
pkg_check_modules(LIBAVUTIL REQUIRED libavutil)
pkg_check_modules(LIBSWRESAMPLE REQUIRED libswresample)
pkg_check_modules(LIBSWSCALE REQUIRED libswscale)

add_library(osmium_linux_engine SHARED
    LinuxHost.cpp
    LinuxAudio.cpp
    LinuxCapture.cpp
    LinuxEncoder.cpp
    LinuxInput.cpp
    "${MOBILE}/MobileCrypto.cpp"
    "${MOBILE}/MobileTransport.cpp"
    "${MOBILE}/VideoReassembler.cpp"
    "${MOBILE}/AndroidAudioEngine.cpp"
    "${MOBILE}/OsmiumMobileApi.cpp"
)
set_target_properties(osmium_linux_engine PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_include_directories(osmium_linux_engine PRIVATE . compat "${MOBILE}" "${REPO}/native/osmium-engine/include"
    ${PIPEWIRE_INCLUDE_DIRS} ${DBUS_INCLUDE_DIRS} ${LIBPULSE_INCLUDE_DIRS} ${LIBAVCODEC_INCLUDE_DIRS} ${LIBAVUTIL_INCLUDE_DIRS}
    ${LIBSWRESAMPLE_INCLUDE_DIRS} ${LIBSWSCALE_INCLUDE_DIRS})
target_compile_options(osmium_linux_engine PRIVATE -fvisibility=hidden -Wall)
target_link_libraries(osmium_linux_engine PRIVATE opus mbedcrypto
    ${PIPEWIRE_LIBRARIES} ${DBUS_LIBRARIES} ${LIBPULSE_LIBRARIES} ${LIBAVCODEC_LIBRARIES} ${LIBAVUTIL_LIBRARIES}
    ${LIBSWRESAMPLE_LIBRARIES} ${LIBSWSCALE_LIBRARIES} pthread)

# 协议回归基线：复用 mac 的 HostProtocolTest（纯协议/密码学，无平台调用）
add_executable(osmium_host_protocol_test EXCLUDE_FROM_ALL
    "${REPO}/mac/macos/engine/tests/HostProtocolTest.cpp"
    "${MOBILE}/MobileCrypto.cpp"
    "${MOBILE}/MobileTransport.cpp")
target_include_directories(osmium_host_protocol_test PRIVATE compat "${MOBILE}" "${REPO}/native/osmium-engine/include")
target_link_libraries(osmium_host_protocol_test PRIVATE mbedcrypto pthread)

# 采集→编码管线冒烟（独立工具，不进库）
add_executable(osmium_linux_pipeline_smoke EXCLUDE_FROM_ALL
    tests/PipelineSmoke.cpp LinuxCapture.cpp LinuxEncoder.cpp)
set_target_properties(osmium_linux_pipeline_smoke PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_include_directories(osmium_linux_pipeline_smoke PRIVATE . compat "${MOBILE}" "${REPO}/native/osmium-engine/include"
    ${PIPEWIRE_INCLUDE_DIRS} ${DBUS_INCLUDE_DIRS} ${LIBAVCODEC_INCLUDE_DIRS} ${LIBAVUTIL_INCLUDE_DIRS}
    ${LIBSWSCALE_INCLUDE_DIRS})
target_link_libraries(osmium_linux_pipeline_smoke PRIVATE
    ${PIPEWIRE_LIBRARIES} ${DBUS_LIBRARIES} ${LIBAVCODEC_LIBRARIES} ${LIBAVUTIL_LIBRARIES}
    ${LIBSWSCALE_LIBRARIES} pthread)

# 被控端 daemon：信令（WebSocket JSON）+ 会话编排（OsmiumLinux_*）。
# Mobile* 直编进目标（照 osmium_host_protocol_test 先例），避免与 .so 双份
# MobileTransport 的 ODR 隐患。
add_executable(osmium-linux-daemon EXCLUDE_FROM_ALL
    LinuxDaemon.cpp SignalingClient.cpp WebSocketClient.cpp
    LinuxHost.cpp LinuxAudio.cpp LinuxClipboard.cpp LinuxInput.cpp LinuxCapture.cpp LinuxEncoder.cpp
    "${MOBILE}/MobileCrypto.cpp" "${MOBILE}/MobileTransport.cpp")
target_include_directories(osmium-linux-daemon PRIVATE . compat "${MOBILE}" "${REPO}/native/osmium-engine/include"
    "${MBEDTLS}/include"
    ${PIPEWIRE_INCLUDE_DIRS} ${DBUS_INCLUDE_DIRS} ${LIBPULSE_INCLUDE_DIRS} ${LIBAVCODEC_INCLUDE_DIRS} ${LIBAVUTIL_INCLUDE_DIRS}
    ${LIBSWRESAMPLE_INCLUDE_DIRS} ${LIBSWSCALE_INCLUDE_DIRS})
target_link_libraries(osmium-linux-daemon PRIVATE opus mbedcrypto mbedtls mbedx509 z
    ${PIPEWIRE_LIBRARIES} ${DBUS_LIBRARIES} ${LIBPULSE_LIBRARIES} ${LIBAVCODEC_LIBRARIES} ${LIBAVUTIL_LIBRARIES}
    ${LIBSWRESAMPLE_LIBRARIES} ${LIBSWSCALE_LIBRARIES} pthread)

# 剪贴板冒烟：AuxTransferChannel 分块/ACK/回声抑制往返
add_executable(osmium_clipboard_smoke EXCLUDE_FROM_ALL tests/ClipboardSmoke.cpp LinuxClipboard.cpp)
set_target_properties(osmium_clipboard_smoke PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_include_directories(osmium_clipboard_smoke PRIVATE .)
target_link_libraries(osmium_clipboard_smoke PRIVATE z pthread)

# 输入冒烟：手柄 XInput 映射 + 触摸 MT-B + FF 震动 + release_all
add_executable(osmium_input_smoke EXCLUDE_FROM_ALL tests/InputSmoke.cpp LinuxInput.cpp)
set_target_properties(osmium_input_smoke PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_include_directories(osmium_input_smoke PRIVATE . "${REPO}/native/osmium-engine/include")
target_link_libraries(osmium_input_smoke PRIVATE pthread)

# 音频冒烟：monitor 回环 -> Opus（tone/quiet 载荷比验证）
add_executable(osmium_linux_audio_smoke EXCLUDE_FROM_ALL tests/AudioSmoke.cpp LinuxAudio.cpp)
set_target_properties(osmium_linux_audio_smoke PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_include_directories(osmium_linux_audio_smoke PRIVATE . compat "${MOBILE}" "${REPO}/native/osmium-engine/include"
    ${LIBPULSE_INCLUDE_DIRS} ${LIBSWRESAMPLE_INCLUDE_DIRS} ${LIBAVUTIL_INCLUDE_DIRS})
target_link_libraries(osmium_linux_audio_smoke PRIVATE opus
    ${LIBPULSE_LIBRARIES} ${LIBSWRESAMPLE_LIBRARIES} ${LIBAVUTIL_LIBRARIES} pthread)
