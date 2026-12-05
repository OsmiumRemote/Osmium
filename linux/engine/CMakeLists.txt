cmake_minimum_required(VERSION 3.22)
project(osmium_linux_engine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# linux/engine -> repository root
get_filename_component(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(MOBILE "${REPO}/mobile/android/app/src/main/cpp")
set(MBEDTLS "${REPO}/mobile/third_party/mbedtls")
if(NOT EXISTS "${MBEDTLS}/CMakeLists.txt")
    message(FATAL_ERROR "Run git submodule update --init --recursive from the repository root")
endif()

# mbedtls / opus: match mac/macos/engine/CMakeLists.txt usage (static, EXCLUDE_FROM_ALL)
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
    LinuxFileTransfer.cpp
    LinuxClientDecoder.cpp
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

# Protocol regression baseline: reuse mac's HostProtocolTest (pure protocol/crypto, no platform calls)
add_executable(osmium_host_protocol_test EXCLUDE_FROM_ALL
    "${REPO}/mac/macos/engine/tests/HostProtocolTest.cpp"
    "${MOBILE}/MobileCrypto.cpp"
    "${MOBILE}/MobileTransport.cpp")
target_include_directories(osmium_host_protocol_test PRIVATE compat "${MOBILE}" "${REPO}/native/osmium-engine/include")
target_link_libraries(osmium_host_protocol_test PRIVATE mbedcrypto pthread)

# Capture-to-encode pipeline smoke (standalone tool, not part of the library)
add_executable(osmium_linux_pipeline_smoke EXCLUDE_FROM_ALL
    tests/PipelineSmoke.cpp LinuxCapture.cpp LinuxEncoder.cpp)
set_target_properties(osmium_linux_pipeline_smoke PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_include_directories(osmium_linux_pipeline_smoke PRIVATE . compat "${MOBILE}" "${REPO}/native/osmium-engine/include"
    ${PIPEWIRE_INCLUDE_DIRS} ${DBUS_INCLUDE_DIRS} ${LIBAVCODEC_INCLUDE_DIRS} ${LIBAVUTIL_INCLUDE_DIRS}
    ${LIBSWSCALE_INCLUDE_DIRS})
target_link_libraries(osmium_linux_pipeline_smoke PRIVATE
    ${PIPEWIRE_LIBRARIES} ${DBUS_LIBRARIES} ${LIBAVCODEC_LIBRARIES} ${LIBAVUTIL_LIBRARIES}
    ${LIBSWSCALE_LIBRARIES} pthread)

# Host-side daemon: signaling (WebSocket JSON) + session orchestration (OsmiumLinux_*).
# Mobile* sources are compiled straight into the target (following the osmium_host_protocol_test
# precedent) to avoid the ODR hazard of a second copy of MobileTransport in the .so.
add_executable(osmium-linux-daemon EXCLUDE_FROM_ALL
    LinuxDaemon.cpp SignalingClient.cpp WebSocketClient.cpp
    LinuxHost.cpp LinuxAudio.cpp LinuxClipboard.cpp LinuxInput.cpp LinuxCapture.cpp LinuxEncoder.cpp LinuxFileTransfer.cpp LinuxClientDecoder.cpp
    "${MOBILE}/MobileCrypto.cpp" "${MOBILE}/MobileTransport.cpp")
target_include_directories(osmium-linux-daemon PRIVATE . compat "${MOBILE}" "${REPO}/native/osmium-engine/include"
    "${MBEDTLS}/include"
    ${PIPEWIRE_INCLUDE_DIRS} ${DBUS_INCLUDE_DIRS} ${LIBPULSE_INCLUDE_DIRS} ${LIBAVCODEC_INCLUDE_DIRS} ${LIBAVUTIL_INCLUDE_DIRS}
    ${LIBSWRESAMPLE_INCLUDE_DIRS} ${LIBSWSCALE_INCLUDE_DIRS})
target_link_libraries(osmium-linux-daemon PRIVATE opus mbedcrypto mbedtls mbedx509 z
    ${PIPEWIRE_LIBRARIES} ${DBUS_LIBRARIES} ${LIBPULSE_LIBRARIES} ${LIBAVCODEC_LIBRARIES} ${LIBAVUTIL_LIBRARIES}
    ${LIBSWRESAMPLE_LIBRARIES} ${LIBSWSCALE_LIBRARIES} pthread)

# Clipboard smoke: AuxTransferChannel chunking/ACK/echo-suppression round trip
add_executable(osmium_clipboard_smoke EXCLUDE_FROM_ALL tests/ClipboardSmoke.cpp LinuxClipboard.cpp)
add_executable(osmium_file_transfer_smoke EXCLUDE_FROM_ALL tests/FileTransferSmoke.cpp LinuxFileTransfer.cpp)
# Controller-side decode smoke: encode with LinuxEncoder, decode with LinuxClientDecoder
add_executable(osmium_client_decode_smoke EXCLUDE_FROM_ALL
    tests/ClientDecodeSmoke.cpp LinuxEncoder.cpp LinuxClientDecoder.cpp)
target_include_directories(osmium_client_decode_smoke PRIVATE . compat "${MOBILE}" "${REPO}/native/osmium-engine/include"
    ${LIBAVCODEC_INCLUDE_DIRS} ${LIBAVUTIL_INCLUDE_DIRS} ${LIBSWSCALE_INCLUDE_DIRS})
target_link_libraries(osmium_client_decode_smoke PRIVATE
    ${LIBAVCODEC_LIBRARIES} ${LIBAVUTIL_LIBRARIES} ${LIBSWSCALE_LIBRARIES} pthread)
# The client decoder belongs to the client library surface too

target_include_directories(osmium_file_transfer_smoke PRIVATE .)
set_target_properties(osmium_clipboard_smoke PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_include_directories(osmium_clipboard_smoke PRIVATE .)
target_link_libraries(osmium_clipboard_smoke PRIVATE z pthread)

# Input smoke: gamepad XInput mapping + MT-B touch + FF rumble + release_all
add_executable(osmium_input_smoke EXCLUDE_FROM_ALL tests/InputSmoke.cpp LinuxInput.cpp)
set_target_properties(osmium_input_smoke PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_include_directories(osmium_input_smoke PRIVATE . "${REPO}/native/osmium-engine/include")
target_link_libraries(osmium_input_smoke PRIVATE pthread)

# Audio smoke: monitor loopback -> Opus (tone/quiet payload-ratio check)
add_executable(osmium_linux_audio_smoke EXCLUDE_FROM_ALL tests/AudioSmoke.cpp LinuxAudio.cpp)
set_target_properties(osmium_linux_audio_smoke PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_include_directories(osmium_linux_audio_smoke PRIVATE . compat "${MOBILE}" "${REPO}/native/osmium-engine/include"
    ${LIBPULSE_INCLUDE_DIRS} ${LIBSWRESAMPLE_INCLUDE_DIRS} ${LIBAVUTIL_INCLUDE_DIRS})
target_link_libraries(osmium_linux_audio_smoke PRIVATE opus
    ${LIBPULSE_LIBRARIES} ${LIBSWRESAMPLE_LIBRARIES} ${LIBAVUTIL_LIBRARIES} pthread)
