cmake_minimum_required(VERSION 3.16)
project(lucent VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(LUCENT_FORMAT_BACKEND "auto" CACHE STRING "Logger formatter: auto, std, fmt, or none")
set_property(CACHE LUCENT_FORMAT_BACKEND PROPERTY STRINGS auto std fmt none)
if(LUCENT_FORMAT_BACKEND STREQUAL "fmt")
  if(NOT TARGET fmt::fmt)  # a consumer that builds fmt itself gives its own
    find_package(fmt CONFIG REQUIRED)
  endif()
elseif(NOT LUCENT_FORMAT_BACKEND STREQUAL "auto" AND
       NOT LUCENT_FORMAT_BACKEND STREQUAL "std" AND
       NOT LUCENT_FORMAT_BACKEND STREQUAL "none")
  message(FATAL_ERROR "LUCENT_FORMAT_BACKEND must be auto, std, fmt, or none")
endif()

add_library(lucent STATIC
  src/clip.cpp
  src/clip_recorder.cpp
  src/config.cpp
  src/content.cpp
  src/count_histogram.cpp
  src/cvar.cpp
  src/http.cpp
  src/bug_report.cpp
  src/byte_stream.cpp
  src/http_client.cpp
  src/websocket.cpp
  src/ipv4.cpp
  src/jpeg_decode.cpp
  src/jpeg_encode.cpp
  src/json.cpp
  src/line_socket.cpp
  src/log.cpp
  src/log_c.cpp
  src/network_interfaces.cpp
  src/operation_meter.cpp
  src/platform.cpp
  src/player_devices.cpp
  src/privacy.cpp
  src/rollback/session.cpp
  src/rotation.cpp
  src/stop_signals.cpp
  src/text.cpp
  src/thread_work_counter.cpp
  src/touch.cpp
  src/udp_socket.cpp
  src/url.cpp
  src/version.cpp
  src/work_clock.cpp
)
add_library(lucent::lucent ALIAS lucent)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_lucent_build_zip_default ON)
else()
  set(_lucent_build_zip_default OFF)
endif()
option(LUCENT_BUILD_ZIP "Build lucent's zlib-backed ZIP extraction target"
       ${_lucent_build_zip_default})
unset(_lucent_build_zip_default)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_lucent_build_online_default ON)
else()
  set(_lucent_build_online_default OFF)
endif()

if(LUCENT_BUILD_ZIP)
  find_package(ZLIB REQUIRED)
  add_library(lucent_zip STATIC src/zip.cpp src/zip_reader.cpp src/zip_directory.cpp src/zip_entry.cpp)
  add_library(lucent::zip ALIAS lucent_zip)
  target_link_libraries(lucent_zip PUBLIC ZLIB::ZLIB)
  target_include_directories(lucent_zip PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  )
  target_compile_features(lucent_zip PUBLIC cxx_std_20)
  set_target_properties(lucent_zip PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

option(LUCENT_BUILD_WINE_PREFIX "Build lucent's Wine prefix target"
       ${_lucent_build_online_default})
if(LUCENT_BUILD_WINE_PREFIX)
  add_library(lucent_wine_prefix STATIC
    src/wine_prefix/build_files.cpp src/wine_prefix/kind.cpp src/wine_prefix/merge.cpp
    src/wine_prefix/registry.cpp src/wine_prefix/user_folders.cpp)
  add_library(lucent::wine_prefix ALIAS lucent_wine_prefix)
  target_link_libraries(lucent_wine_prefix PUBLIC lucent)
  target_compile_features(lucent_wine_prefix PUBLIC cxx_std_20)
  if(MSVC)
    target_compile_options(lucent_wine_prefix PRIVATE /W4)
  else()
    target_compile_options(lucent_wine_prefix PRIVATE -Wall -Wextra -Wpedantic)
  endif()
  set_target_properties(lucent_wine_prefix PROPERTIES
    POSITION_INDEPENDENT_CODE ON EXPORT_NAME wine_prefix)
endif()

option(LUCENT_BUILD_FILE_DIALOG "Build lucent's optional Linux GTK3 picker and GIO file reader" OFF)
if(LUCENT_BUILD_FILE_DIALOG)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID)
    message(FATAL_ERROR "lucent::file_dialog currently supports Linux desktops only")
  endif()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET gtk+-3.0>=3.20)
  pkg_check_modules(GIO_UNIX REQUIRED IMPORTED_TARGET gio-unix-2.0)
  add_library(lucent_file_dialog STATIC
    src/file_dialog.cpp src/file_read.cpp src/file_read_open.cpp
    src/file_store.cpp src/file_store_directory.cpp)
  add_library(lucent::file_dialog ALIAS lucent_file_dialog)
  target_link_libraries(lucent_file_dialog PRIVATE lucent PkgConfig::GTK3 PkgConfig::GIO_UNIX)
  target_include_directories(lucent_file_dialog PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
  target_compile_features(lucent_file_dialog PUBLIC cxx_std_20)
  target_compile_options(lucent_file_dialog PRIVATE -Wall -Wextra -Wpedantic)
  set_target_properties(lucent_file_dialog PROPERTIES
    POSITION_INDEPENDENT_CODE ON EXPORT_NAME file_dialog)
endif()

option(LUCENT_BUILD_ONLINE "Build lucent's OpenSSL-backed peer-to-peer transport target"
       ${_lucent_build_online_default})
if(LUCENT_BUILD_ONLINE)
  find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto SSL)
  add_library(lucent_online STATIC
    src/p2p/connector.cpp src/p2p/crypto.cpp src/p2p/descriptor.cpp src/p2p/direct.cpp
    src/p2p/directory.cpp src/p2p/firebase_directory.cpp src/p2p/handshake.cpp
    src/p2p/http_directory.cpp src/p2p/letter.cpp src/p2p/lobby_board.cpp src/p2p/lobby_seats.cpp
    src/p2p/nat_pmp.cpp src/p2p/nostr.cpp src/p2p/nostr_directory.cpp src/p2p/nostr_relay.cpp
    src/p2p/packet_seal.cpp src/p2p/path.cpp src/p2p/path_bridge.cpp src/p2p/port_lease.cpp
    src/p2p/reliable_link.cpp src/p2p/rendezvous.cpp src/p2p/schnorr.cpp src/p2p/stun.cpp src/p2p/tls_stream.cpp
    src/p2p/upnp_igd.cpp src/p2p/virtual_lan.cpp)
  add_library(lucent::online ALIAS lucent_online)
  target_link_libraries(lucent_online PUBLIC lucent OpenSSL::SSL OpenSSL::Crypto)
  # Where the system keeps its TLS roots.
  if(ANDROID)
    target_sources(lucent_online PRIVATE src/p2p/tls_roots_android.cpp)
  elseif(WIN32)
    target_sources(lucent_online PRIVATE src/p2p/tls_roots_windows.cpp)
    target_link_libraries(lucent_online PRIVATE crypt32)
  elseif(APPLE)
    target_sources(lucent_online PRIVATE src/p2p/tls_roots_macos.cpp)
    target_link_libraries(lucent_online PRIVATE "-framework Security" "-framework CoreFoundation")
  else()
    target_sources(lucent_online PRIVATE src/p2p/tls_roots_default.cpp)
  endif()
  target_include_directories(lucent_online PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
  target_include_directories(lucent_online PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_compile_features(lucent_online PUBLIC cxx_std_20)
  if(MSVC)
    target_compile_options(lucent_online PRIVATE /W4)
  else()
    target_compile_options(lucent_online PRIVATE -Wall -Wextra -Wpedantic)
  endif()
  set_target_properties(lucent_online PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME online)
  # The self-hosted lobby list, for a server someone rents or a consumer's lab.
  if(NOT ANDROID)
    add_executable(lucent_lobby_server src/p2p/lobby_server_main.cpp)
    target_link_libraries(lucent_lobby_server PRIVATE lucent::online)
  endif()
  # A lab's own relay, for labs with no internet; a consumer's lab depends on the target by name.
  if(NOT ANDROID)
    add_executable(lucent_nostr_relay src/p2p/nostr_relay_main.cpp)
    target_link_libraries(lucent_nostr_relay PRIVATE lucent::online)
  endif()
endif()

option(LUCENT_BUILD_ZEROTIER "Build lucent's embedded ZeroTier backend (libzt), which a game opts into"
       ${_lucent_build_online_default})
if(LUCENT_BUILD_ZEROTIER)
  if(NOT TARGET lucent_online)
    message(FATAL_ERROR "LUCENT_BUILD_ZEROTIER needs LUCENT_BUILD_ONLINE")
  endif()
  find_package(libzt CONFIG QUIET)
  if(NOT libzt_FOUND)
    message(FATAL_ERROR "lucent::zerotier needs libzt from github.com/SomeoneIsWorking/libzt "
      "(revision in docs/p2p.md) installed into a prefix on CMAKE_PREFIX_PATH: "
      "cmake -S libzt -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIB=OFF "
      "-DBUILD_HOST_SELFTEST=OFF -DCMAKE_INSTALL_PREFIX=<prefix> && cmake --build build "
      "&& cmake --install build")
  endif()
  add_library(lucent_zerotier STATIC src/p2p/zerotier.cpp)
  add_library(lucent::zerotier ALIAS lucent_zerotier)
  target_link_libraries(lucent_zerotier PUBLIC lucent::online PRIVATE libzt::zt)
  target_compile_features(lucent_zerotier PUBLIC cxx_std_20)
  if(MSVC)
    target_compile_options(lucent_zerotier PRIVATE /W4)
  else()
    target_compile_options(lucent_zerotier PRIVATE -Wall -Wextra -Wpedantic)
  endif()
  set_target_properties(lucent_zerotier PROPERTIES POSITION_INDEPENDENT_CODE ON
    EXPORT_NAME zerotier)
  # A lab's own root, for labs with no internet; a consumer's lab depends on the target by name.
  if(NOT ANDROID)
    add_executable(lucent_zerotier_root src/p2p/zerotier_root_main.cpp)
    target_link_libraries(lucent_zerotier_root PRIVATE lucent::zerotier)
  endif()
endif()

find_package(Threads REQUIRED)
target_link_libraries(lucent PUBLIC Threads::Threads)
if(WIN32)
  target_link_libraries(lucent PUBLIC ws2_32 iphlpapi)
endif()
if(ANDROID)
  # liblog: the default sink writes through __android_log_write, because an app's
  # stderr goes nowhere on a device.
  target_link_libraries(lucent PUBLIC log)
endif()
if(LUCENT_FORMAT_BACKEND STREQUAL "fmt")
  target_link_libraries(lucent PUBLIC fmt::fmt)
  target_compile_definitions(lucent PUBLIC LUCENT_USE_FMT=1 LUCENT_DISABLE_STD_FORMAT=1)
elseif(LUCENT_FORMAT_BACKEND STREQUAL "none")
  target_compile_definitions(lucent PUBLIC LUCENT_DISABLE_STD_FORMAT=1)
endif()

target_include_directories(lucent PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)
target_compile_features(lucent PUBLIC cxx_std_20)
set_target_properties(lucent PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The two variables lucent reads for ITSELF — which debug channels are on, and where output goes.
# A consumer whose users already type another name sets these before add_subdirectory/FetchContent:
#
#     set(LUCENT_CHANNEL_ENV  "PSXPORT_DEBUG")
#     set(LUCENT_LOG_FILE_ENV "PSXPORT_LOG_FILE")
#     add_subdirectory(vendor/lucent)
#
# Build-time and not a runtime call ON PURPOSE: a setter has to be invoked by something, and whatever
# logs before it runs is silently dropped. Baked in, the very first lucent::debug() in the process —
# including one from a static initialiser — already reads the right variable.
foreach(_lucent_env LUCENT_CHANNEL_ENV LUCENT_LOG_FILE_ENV)
  if(${_lucent_env})
    target_compile_definitions(lucent PRIVATE ${_lucent_env}="${${_lucent_env}}")
  endif()
endforeach()

if(MSVC)
  target_compile_options(lucent PRIVATE /W4)
else()
  target_compile_options(lucent PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Tests are for developing lucent itself; a consumer adding this via add_subdirectory or FetchContent
# does not build them.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  option(LUCENT_BUILD_TESTS "Build lucent's tests" ON)
  if(LUCENT_BUILD_TESTS)
    enable_testing()
    # Every test uses assert for both checks and expected side effects. Keep it
    # active even when the library is built in Release mode.
    if(MSVC)
      add_compile_options(/UNDEBUG)
    else()
      add_compile_options(-UNDEBUG)
    endif()
    add_executable(lucent_tests tests/test_lucent.cpp)
    # The Channel tests spawn threads to prove a handle tracks the enabled set under concurrency.
    target_link_libraries(lucent_tests PRIVATE lucent Threads::Threads)
    add_test(NAME lucent_tests COMMAND lucent_tests)

    add_executable(lucent_bug_report_tests tests/test_bug_report.cpp)
    target_link_libraries(lucent_bug_report_tests PRIVATE lucent)
    add_test(NAME lucent_bug_report_tests COMMAND lucent_bug_report_tests)

    add_executable(lucent_privacy_tests tests/test_privacy.cpp)
    target_link_libraries(lucent_privacy_tests PRIVATE lucent)
    add_test(NAME lucent_privacy_tests COMMAND lucent_privacy_tests)

    add_executable(lucent_http_tests tests/test_http.cpp)
    target_link_libraries(lucent_http_tests PRIVATE lucent Threads::Threads)
    if(WIN32)
      target_link_libraries(lucent_http_tests PRIVATE iphlpapi)
    endif()
    add_test(NAME lucent_http_tests COMMAND lucent_http_tests)

    add_executable(lucent_http_client_tests tests/test_http_client.cpp)
    target_link_libraries(lucent_http_client_tests PRIVATE lucent Threads::Threads)
    target_include_directories(lucent_http_client_tests PRIVATE src)
    add_test(NAME lucent_http_client_tests COMMAND lucent_http_client_tests)

    add_executable(lucent_network_interfaces_tests tests/test_network_interfaces.cpp)
    target_link_libraries(lucent_network_interfaces_tests PRIVATE lucent)
    add_test(NAME lucent_network_interfaces_tests COMMAND lucent_network_interfaces_tests)

    add_executable(lucent_touch_tests tests/test_touch.cpp)
    target_link_libraries(lucent_touch_tests PRIVATE lucent)
    add_test(NAME lucent_touch_tests COMMAND lucent_touch_tests)
    add_executable(lucent_player_devices_tests tests/test_player_devices.cpp)
    target_link_libraries(lucent_player_devices_tests PRIVATE lucent)
    add_test(NAME lucent_player_devices_tests COMMAND lucent_player_devices_tests)

    add_executable(lucent_rollback_tests tests/test_rollback.cpp)
    target_link_libraries(lucent_rollback_tests PRIVATE lucent)
    add_test(NAME lucent_rollback_tests COMMAND lucent_rollback_tests)

    add_executable(lucent_clip_tests tests/test_clip.cpp)
    target_link_libraries(lucent_clip_tests PRIVATE lucent)
    add_test(NAME lucent_clip_tests COMMAND lucent_clip_tests)

    add_executable(lucent_worker_tests tests/test_worker.cpp)
    target_link_libraries(lucent_worker_tests PRIVATE lucent)
    add_test(NAME lucent_worker_tests COMMAND lucent_worker_tests)

    if(NOT WIN32)
      add_executable(lucent_stop_signals_tests tests/test_stop_signals.cpp)
      target_link_libraries(lucent_stop_signals_tests PRIVATE lucent)
      add_test(NAME lucent_stop_signals_tests COMMAND lucent_stop_signals_tests)
    endif()

    add_executable(lucent_url_tests tests/test_url.cpp)
    target_link_libraries(lucent_url_tests PRIVATE lucent)
    add_test(NAME lucent_url_tests COMMAND lucent_url_tests)

    add_executable(lucent_json_tests tests/test_json.cpp)
    target_link_libraries(lucent_json_tests PRIVATE lucent)
    add_test(NAME lucent_json_tests COMMAND lucent_json_tests)

    add_executable(lucent_text_tests tests/test_text.cpp)
    target_link_libraries(lucent_text_tests PRIVATE lucent)
    add_test(NAME lucent_text_tests COMMAND lucent_text_tests)

    if(NOT WIN32)
      add_executable(lucent_line_socket_tests tests/test_line_socket.cpp)
      target_link_libraries(lucent_line_socket_tests PRIVATE lucent)
      add_test(NAME lucent_line_socket_tests COMMAND lucent_line_socket_tests)
    endif()

    add_executable(lucent_platform_tests tests/test_platform.cpp)
    target_link_libraries(lucent_platform_tests PRIVATE lucent)
    add_test(NAME lucent_platform_tests COMMAND lucent_platform_tests)

    add_executable(lucent_cvar_tests tests/test_cvar.cpp)
    target_link_libraries(lucent_cvar_tests PRIVATE lucent)
    add_test(NAME lucent_cvar_tests COMMAND lucent_cvar_tests)
    set_tests_properties(lucent_cvar_tests PROPERTIES TIMEOUT 30)

    add_executable(lucent_perf_tests tests/test_perf.cpp)
    target_link_libraries(lucent_perf_tests PRIVATE lucent Threads::Threads)
    add_test(NAME lucent_perf_tests COMMAND lucent_perf_tests)

    add_executable(lucent_version_tests tests/test_version.cpp)
    target_link_libraries(lucent_version_tests PRIVATE lucent)
    add_test(NAME lucent_version_tests COMMAND lucent_version_tests)

    add_executable(lucent_content_tests tests/test_content.cpp)
    target_link_libraries(lucent_content_tests PRIVATE lucent)
    add_test(NAME lucent_content_tests COMMAND lucent_content_tests
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/sha256.txt")

    add_executable(lucent_core_portability_tests tests/test_core_portability.cpp)
    target_compile_definitions(lucent_core_portability_tests PRIVATE LUCENT_DISABLE_STD_FORMAT=1)
    target_link_libraries(lucent_core_portability_tests PRIVATE lucent)
    add_test(NAME lucent_core_portability_tests COMMAND lucent_core_portability_tests)

    if(TARGET lucent_wine_prefix)
      add_executable(lucent_wine_prefix_tests tests/test_wine_prefix.cpp)
      target_link_libraries(lucent_wine_prefix_tests PRIVATE lucent::wine_prefix)
      add_test(NAME lucent_wine_prefix_tests COMMAND lucent_wine_prefix_tests
        "${CMAKE_CURRENT_BINARY_DIR}/wine-prefix-tests")
    endif()

    if(TARGET lucent_zip)
      add_executable(lucent_zip_tests tests/test_zip.cpp)
      target_link_libraries(lucent_zip_tests PRIVATE lucent::zip)
      add_test(NAME lucent_zip_tests COMMAND lucent_zip_tests)
      add_executable(lucent_zip64_tests tests/test_zip64.cpp)
      target_link_libraries(lucent_zip64_tests PRIVATE lucent::zip)
      add_test(NAME lucent_zip64_tests COMMAND lucent_zip64_tests)
      add_executable(lucent_zip_links_tests tests/test_zip_links.cpp)
      target_link_libraries(lucent_zip_links_tests PRIVATE lucent::zip)
      add_test(NAME lucent_zip_links_tests COMMAND lucent_zip_links_tests)
      add_executable(lucent_zip_streaming_tests tests/test_zip_streaming.cpp)
      target_include_directories(lucent_zip_streaming_tests PRIVATE src)
      target_link_libraries(lucent_zip_streaming_tests PRIVATE lucent::zip)
      add_test(NAME lucent_zip_streaming_tests COMMAND lucent_zip_streaming_tests)
    endif()

    if(TARGET lucent_online)
      foreach(_lucent_p2p_test crypto descriptor handshake reliable_link stun direct connector
        port_lease path_bridge schnorr tls_stream nostr nostr_directory lobby_board
        firebase_directory virtual_lan letter lobby_seats nostr_relay rendezvous)
        add_executable(lucent_p2p_${_lucent_p2p_test}_tests tests/p2p/test_${_lucent_p2p_test}.cpp)
        target_include_directories(lucent_p2p_${_lucent_p2p_test}_tests PRIVATE src tests)
        target_link_libraries(lucent_p2p_${_lucent_p2p_test}_tests PRIVATE lucent::online)
        add_test(NAME lucent_p2p_${_lucent_p2p_test}_tests
          COMMAND lucent_p2p_${_lucent_p2p_test}_tests)
        set_tests_properties(lucent_p2p_${_lucent_p2p_test}_tests PROPERTIES TIMEOUT 60)
      endforeach()
      if(TARGET lucent_zerotier)
        # One player of the ZeroTier test; a Windows build of it can take the friend's seat.
        add_executable(lucent_p2p_zerotier_peer tests/p2p/zerotier_peer.cpp)
        target_link_libraries(lucent_p2p_zerotier_peer PRIVATE lucent::zerotier)
      endif()
      if(TARGET lucent_zerotier_root AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # ZeroTier sends nothing over loopback: a namespace of its own with a dummy interface.
        add_executable(lucent_p2p_zerotier_tests tests/p2p/test_zerotier.cpp)
        add_dependencies(lucent_p2p_zerotier_tests lucent_p2p_zerotier_peer)
        add_test(NAME lucent_p2p_zerotier_tests
          COMMAND unshare --map-root-user --net sh -c
            "ip link set lo up && ip link add lab0 type dummy && ip addr add 10.77.0.1/24 dev lab0 && ip link set lab0 up && exec \"$0\" \"$@\""
            $<TARGET_FILE:lucent_p2p_zerotier_tests> --root $<TARGET_FILE:lucent_zerotier_root>
            --peer $<TARGET_FILE:lucent_p2p_zerotier_peer>)
        set_tests_properties(lucent_p2p_zerotier_tests PROPERTIES TIMEOUT 180)
      endif()
    endif()

    if(TARGET lucent_file_dialog)
      find_program(LUCENT_XVFB_RUN xvfb-run)
      if(NOT LUCENT_XVFB_RUN)
        message(FATAL_ERROR "File dialog verification requires xvfb-run and xauth")
      endif()
      add_executable(lucent_file_dialog_tests tests/test_file_dialog.cpp)
      find_package(X11 REQUIRED)
      target_link_libraries(lucent_file_dialog_tests PRIVATE
        lucent::file_dialog lucent PkgConfig::GTK3 X11::X11)
      file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/scratch/file-dialog-tests")
      add_test(NAME lucent_file_dialog_tests
        COMMAND "${LUCENT_XVFB_RUN}" -a $<TARGET_FILE:lucent_file_dialog_tests>
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/sha256.txt")
      set_tests_properties(lucent_file_dialog_tests PROPERTIES
        ENVIRONMENT "GTK_USE_PORTAL=0;GSETTINGS_BACKEND=memory;TMPDIR=${CMAKE_CURRENT_SOURCE_DIR}/scratch/file-dialog-tests;XDG_CONFIG_HOME=${CMAKE_CURRENT_SOURCE_DIR}/scratch/file-dialog-tests/config;XDG_DATA_HOME=${CMAKE_CURRENT_SOURCE_DIR}/scratch/file-dialog-tests/data;XDG_CACHE_HOME=${CMAKE_CURRENT_SOURCE_DIR}/scratch/file-dialog-tests/cache" TIMEOUT 30)
      add_test(NAME lucent_file_dialog_no_display
        COMMAND lucent_file_dialog_tests --no-display)
      set_tests_properties(lucent_file_dialog_no_display PROPERTIES
        ENVIRONMENT "DISPLAY=;WAYLAND_DISPLAY=;GDK_BACKEND=x11" TIMEOUT 10)
      add_executable(lucent_file_read_tests tests/test_file_read.cpp)
      target_link_libraries(lucent_file_read_tests PRIVATE lucent::file_dialog lucent PkgConfig::GTK3)
      add_test(NAME lucent_file_read_tests COMMAND lucent_file_read_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/scratch/file-read-tests")
      set_tests_properties(lucent_file_read_tests PROPERTIES TIMEOUT 30)
      add_executable(lucent_file_store_tests tests/test_file_store.cpp)
      target_link_libraries(lucent_file_store_tests PRIVATE lucent::file_dialog lucent)
      add_test(NAME lucent_file_store_tests COMMAND lucent_file_store_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/scratch/file-store-tests")
      set_tests_properties(lucent_file_store_tests PROPERTIES TIMEOUT 30)
    endif()

    # A SECOND binary, compiled from lucent's sources with the consumer-name macros set, because
    # that is the thing under test: `lucent` itself is built with the defaults, and a compile-time
    # name cannot be exercised by linking against a library that did not get it.
    add_executable(lucent_env_name_tests
      tests/test_channel_env_name.cpp src/config.cpp src/log.cpp)
    target_include_directories(lucent_env_name_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_definitions(lucent_env_name_tests PRIVATE
      LUCENT_CHANNEL_ENV="MYAPP_DEBUG" LUCENT_LOG_FILE_ENV="MYAPP_LOG_FILE")
    add_test(NAME lucent_env_name_tests COMMAND lucent_env_name_tests)
    # Set in the ENVIRONMENT, not by the test, on purpose: the call under test happens before main(),
    # so there is no point at which the test could have set it itself.
    set_tests_properties(lucent_env_name_tests PROPERTIES ENVIRONMENT "MYAPP_DEBUG=early")

    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    if(TARGET lucent_file_dialog)
      add_test(NAME gtk_runtime_provisioning
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_gtk_runtime.py")
    endif()
    add_test(NAME cpp_quality
      COMMAND "${Python3_EXECUTABLE}"
              "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_cpp_quality.py"
              "${CMAKE_CURRENT_BINARY_DIR}")
    add_test(NAME cpp_quality_inputs
      COMMAND "${Python3_EXECUTABLE}"
              "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_check_cpp_quality.py")
    add_test(NAME source_structure
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_source_structure.py")
    add_test(NAME source_structure_selftest
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_source_structure.py"
              --selftest)
  endif()
endif()

include(GNUInstallDirs)
install(TARGETS lucent EXPORT lucentTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
if(TARGET lucent_zip)
  install(TARGETS lucent_zip EXPORT lucentTargets
          ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
if(TARGET lucent_file_dialog)
  install(TARGETS lucent_file_dialog EXPORT lucentTargets
          ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT lucentTargets
        FILE lucentTargets.cmake
        NAMESPACE lucent::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/lucent)
