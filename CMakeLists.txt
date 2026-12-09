cmake_minimum_required(VERSION 3.24)
project(LightweightPlayerDiagnostics LANGUAGES C CXX)
include(CTest)
include(FetchContent)
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/archive/v3.12.0.tar.gz
    URL_HASH SHA256=4b92eb0c06d10683f7447ce9406cb97cd4b453be18d7279320f7b2f025c10187
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(nlohmann_json)

add_library(probe_core INTERFACE)
target_compile_features(probe_core INTERFACE cxx_std_20)
target_include_directories(probe_core INTERFACE src)
target_link_libraries(probe_core INTERFACE nlohmann_json::nlohmann_json)
if(MSVC)
    target_compile_options(probe_core INTERFACE /W4 /WX /permissive- /utf-8)
else()
    target_compile_options(probe_core INTERFACE -Wall -Wextra -Wpedantic -Werror)
endif()
if(MINGW AND NOT CMAKE_CXX_FLAGS MATCHES "sanitize")
    target_link_options(probe_core INTERFACE -static)
endif()

if(WIN32)
    enable_language(RC)
    add_library(player_direct_url STATIC src/player/direct_url.cpp src/player/direct_url_prefix.cpp)
    target_link_libraries(player_direct_url PRIVATE probe_core winhttp ws2_32 ole32)
    target_compile_definitions(player_direct_url PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _WIN32_WINNT=0x0A00)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/scripts/stock-mpv-lock.json" player_runtime_lock)
    string(JSON player_runtime_hash GET "${player_runtime_lock}" exeSha256)
    string(JSON player_runtime_version GET "${player_runtime_lock}" version)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS scripts/stock-mpv-lock.json)
    set(player_theme_sources src/player/player_theme.cpp src/player/panel_corners.cpp)
    add_executable(lightweight_player WIN32 src/player/main.cpp src/player/chrome.cpp ${player_theme_sources}
        src/player/popup_menu.cpp
        src/player/navigation.cpp src/player/navigation_names.cpp src/player/playlist_panel.cpp
        src/player/inspector.cpp src/player/url_panel.cpp src/player/clipboard_address.cpp
        src/player/notice_dialog.cpp src/player/speed_panel.cpp
        src/player/timeline_preview.cpp src/player/hint_toast.cpp src/player/thumbnail_service.cpp
        src/player/thumbnail_proxy.cpp src/player/thumbnail_decoder.cpp src/player/mp4_frame_times.cpp
        src/player/shortcuts.cpp src/player/shortcut_files.cpp src/player/shortcut_editor.cpp
        src/player/engine.cpp src/player/resume_store.cpp src/player/settings_directory.cpp
        src/player/capture.cpp src/player/components.cpp src/player/accessibility.cpp
        src/player/screen_brightness.cpp src/player/taskbar_buttons.cpp src/player/player.rc)
    target_include_directories(lightweight_player PRIVATE src/player)
    set_property(SOURCE src/player/player.rc APPEND PROPERTY OBJECT_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/player/player.manifest")
    set_target_properties(lightweight_player PROPERTIES OUTPUT_NAME "Lightweight Player")
    target_compile_definitions(lightweight_player PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
        _WIN32_WINNT=0x0A00 LP_MPV_SHA256="${player_runtime_hash}" LP_MPV_VERSION="${player_runtime_version}")
    target_link_libraries(lightweight_player PRIVATE probe_core player_direct_url gdiplus dwmapi gdi32 user32 comctl32 uxtheme
        comdlg32 shell32 ole32 oleaut32 strmiids uuid advapi32 bcrypt uiautomationcore windowscodecs xmllite shlwapi mpr wbemuuid setupapi powrprof)
    if(MSVC)
        # The resource file supplies the complete asInvoker application manifest.
        target_link_options(lightweight_player PRIVATE /MANIFEST:NO)
    elseif(MINGW)
        # The PE and CodeView headers would otherwise record the time of the Release link.
        target_link_options(lightweight_player PRIVATE -municode
            "$<$<CONFIG:Release>:LINKER:--no-insert-timestamp>")
    endif()
    add_executable(decode_probe src/decode_probe.cpp)
    add_executable(mf_probe src/mf_probe.cpp)
    target_compile_definitions(mf_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    target_link_libraries(mf_probe PRIVATE probe_core mfplat mfuuid ole32 dxgi)
    add_executable(mf_reader_probe src/mf_reader_probe.cpp)
    target_compile_definitions(mf_reader_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    target_link_libraries(mf_reader_probe PRIVATE probe_core mfreadwrite mfplat mf strmiids mfuuid ole32 bcrypt dxguid uuid)
    if(MINGW)
        target_link_options(mf_reader_probe PRIVATE -municode)
    endif()
    target_compile_definitions(decode_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(decode_probe PRIVATE probe_core dxgi d3d11 ole32 dxguid)
    FetchContent_Declare(vpl_headers
        URL https://codeload.github.com/intel/libvpl/tar.gz/c45b5d786bf7cdabbe49ff1bab78693ad78feb78
        URL_HASH SHA256=fe67de2395886910b7d0d752a4d6ea24914fff4ed39a1ddd7265eaea80498183
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_EXPERIMENTAL OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(vpl_headers)
    include(cmake/VplDispatcher.cmake)
    add_executable(vpl_probe src/vpl_probe.cpp)
    target_include_directories(vpl_probe SYSTEM PRIVATE "${vpl_headers_SOURCE_DIR}/api")
    target_compile_definitions(vpl_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    target_link_libraries(vpl_probe PRIVATE probe_core VPL dxgi d3d11 dcomp dxguid bcrypt ole32 gdi32 uuid)
    if(MINGW)
        target_link_options(vpl_probe PRIVATE -municode)
    endif()
endif()
if(BUILD_TESTING)
    add_executable(test_probe_core tests/native/test_probe_core.cpp)
    target_link_libraries(test_probe_core PRIVATE probe_core)
    add_test(NAME probe_core COMMAND test_probe_core)
    add_executable(test_player_rate tests/native/test_player_rate.cpp)
    target_link_libraries(test_player_rate PRIVATE probe_core)
    add_test(NAME player_playback_rate COMMAND test_player_rate)
    add_executable(test_player_seek tests/native/test_player_seek.cpp)
    target_link_libraries(test_player_seek PRIVATE probe_core)
    add_test(NAME player_seek_targets COMMAND test_player_seek)
    add_executable(test_player_seek_history tests/native/test_player_seek_history.cpp)
    target_link_libraries(test_player_seek_history PRIVATE probe_core)
    add_test(NAME player_seek_history COMMAND test_player_seek_history)
    add_executable(test_player_media_range tests/native/test_player_media_range.cpp)
    target_link_libraries(test_player_media_range PRIVATE probe_core)
    add_test(NAME player_media_range COMMAND test_player_media_range)
    add_executable(test_player_navigation_names tests/native/test_player_navigation_names.cpp
        src/player/navigation_names.cpp)
    target_link_libraries(test_player_navigation_names PRIVATE probe_core)
    add_test(NAME player_navigation_names COMMAND test_player_navigation_names)
    if(TARGET decode_probe)
        add_executable(test_player_speed_panel tests/native/test_player_speed_panel.cpp
            src/player/speed_panel.cpp ${player_theme_sources})
        target_include_directories(test_player_speed_panel PRIVATE src/player)
        target_compile_definitions(test_player_speed_panel PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_speed_panel PRIVATE probe_core comctl32 uxtheme user32 gdi32 gdiplus)
        add_test(NAME player_speed_panel_layout COMMAND test_player_speed_panel)
        add_executable(test_player_playlist_panel EXCLUDE_FROM_ALL tests/native/test_player_playlist_panel.cpp
            src/player/playlist_panel.cpp ${player_theme_sources})
        target_include_directories(test_player_playlist_panel PRIVATE src/player)
        target_compile_definitions(test_player_playlist_panel PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_playlist_panel PRIVATE probe_core comctl32 uxtheme user32 gdi32 gdiplus ole32
            oleaut32 uuid uiautomationcore)
        add_executable(test_player_inspector_panel EXCLUDE_FROM_ALL tests/native/test_player_inspector_panel.cpp
            src/player/inspector.cpp ${player_theme_sources})
        target_include_directories(test_player_inspector_panel PRIVATE src/player)
        target_compile_definitions(test_player_inspector_panel PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_inspector_panel PRIVATE probe_core comctl32 uxtheme user32 gdi32 gdiplus)
        # Exercise the ordinary Settings menu against a disposable profile. Only the
        # Windows known-folder resolver differs from the installed player.
        get_target_property(resume_ui_sources lightweight_player SOURCES)
        list(REMOVE_ITEM resume_ui_sources src/player/settings_directory.cpp)
        add_executable(resume_ui_observer WIN32 EXCLUDE_FROM_ALL ${resume_ui_sources}
            tests/native/resume_fixture_directory.cpp)
        add_executable(test_player_chrome_print EXCLUDE_FROM_ALL ${resume_ui_sources}
            tests/native/test_player_chrome_print.cpp)
        set_target_properties(resume_ui_observer PROPERTIES OUTPUT_NAME "resume-ui-observer")
        set(rtmp_paste_sources ${resume_ui_sources})
        list(REMOVE_ITEM rtmp_paste_sources src/player/clipboard_address.cpp)
        add_executable(rtmp_paste_observer WIN32 EXCLUDE_FROM_ALL ${rtmp_paste_sources}
            tests/native/rtmp_fixture_clipboard.cpp)
        set_target_properties(rtmp_paste_observer PROPERTIES OUTPUT_NAME "rtmp-paste-observer")
        add_executable(test_player_rtmp_clipboard tests/native/test_player_rtmp_clipboard.cpp
            src/player/clipboard_address.cpp)
        target_compile_definitions(test_player_rtmp_clipboard PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_rtmp_clipboard PRIVATE probe_core user32)
        add_test(NAME player_rtmp_clipboard COMMAND test_player_rtmp_clipboard)
        set_tests_properties(player_rtmp_clipboard PROPERTIES SKIP_RETURN_CODE 77)
        foreach(property IN ITEMS INCLUDE_DIRECTORIES COMPILE_DEFINITIONS LINK_LIBRARIES LINK_OPTIONS)
            get_target_property(resume_ui_property lightweight_player ${property})
            if(resume_ui_property)
                set_property(TARGET resume_ui_observer test_player_chrome_print rtmp_paste_observer PROPERTY
                    ${property} "${resume_ui_property}")
            endif()
        endforeach()
        add_executable(test_thumbnail_service tests/native/test_thumbnail_service.cpp src/player/thumbnail_service.cpp)
        target_compile_definitions(test_thumbnail_service PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
        target_link_libraries(test_thumbnail_service PRIVATE probe_core)
        add_test(NAME player_thumbnail_service COMMAND test_thumbnail_service)
        add_executable(test_thumbnail_proxy tests/native/test_thumbnail_proxy.cpp src/player/thumbnail_proxy.cpp)
        add_executable(fuzz_thumbnail_proxy EXCLUDE_FROM_ALL tests/native/fuzz_thumbnail_proxy.cpp src/player/thumbnail_proxy.cpp)
        foreach(target IN ITEMS test_thumbnail_proxy fuzz_thumbnail_proxy)
            target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _WIN32_WINNT=0x0A00)
            target_link_libraries(${target} PRIVATE probe_core xmllite shlwapi ole32 uuid)
        endforeach()
        add_test(NAME player_thumbnail_proxy COMMAND test_thumbnail_proxy)
        add_executable(test_player_mp4_frame_times tests/native/test_player_mp4_frame_times.cpp
            src/player/mp4_frame_times.cpp)
        target_compile_definitions(test_player_mp4_frame_times PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_mp4_frame_times PRIVATE probe_core shlwapi)
        add_test(NAME player_mp4_frame_times COMMAND test_player_mp4_frame_times)
        add_executable(test_player_avc_format tests/native/test_player_avc_format.cpp
            src/player/mp4_frame_times.cpp)
        target_compile_definitions(test_player_avc_format PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_avc_format PRIVATE probe_core shlwapi)
        add_test(NAME player_avc_format COMMAND test_player_avc_format)
        add_executable(test_player_swipe_level tests/native/test_player_swipe_level.cpp)
        target_compile_definitions(test_player_swipe_level PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_include_directories(test_player_swipe_level PRIVATE src/player)
        target_link_libraries(test_player_swipe_level PRIVATE probe_core)
        add_test(NAME player_swipe_level COMMAND test_player_swipe_level)
        add_executable(test_player_brightness_target tests/native/test_player_brightness_target.cpp
            src/player/screen_brightness.cpp)
        target_compile_definitions(test_player_brightness_target PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_brightness_target PRIVATE probe_core setupapi wbemuuid ole32 oleaut32 user32 powrprof)
        add_test(NAME player_brightness_target COMMAND test_player_brightness_target)
        # Needs an interactive desktop with Explorer's taskbar, so it is run by the UI harness, not CTest.
        add_executable(test_player_taskbar_buttons EXCLUDE_FROM_ALL tests/native/test_player_taskbar_buttons.cpp
            src/player/taskbar_buttons.cpp src/player/chrome.cpp ${player_theme_sources})
        target_compile_definitions(test_player_taskbar_buttons PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_include_directories(test_player_taskbar_buttons PRIVATE src/player)
        target_link_options(test_player_taskbar_buttons PRIVATE -municode)
        target_link_libraries(test_player_taskbar_buttons PRIVATE probe_core gdiplus dwmapi gdi32 user32 comctl32
            uxtheme shell32 ole32 oleaut32 uuid advapi32)
        add_executable(test_player_thumbnail_decoder EXCLUDE_FROM_ALL tests/native/test_player_thumbnail_decoder.cpp
            src/player/thumbnail_decoder.cpp src/player/engine.cpp src/player/resume_store.cpp
            src/player/settings_directory.cpp src/player/mp4_frame_times.cpp src/player/capture.cpp)
        target_compile_definitions(test_player_thumbnail_decoder PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
            _WIN32_WINNT=0x0A00 LP_MPV_SHA256="${player_runtime_hash}" LP_MPV_VERSION="${player_runtime_version}")
        target_link_libraries(test_player_thumbnail_decoder PRIVATE probe_core player_direct_url bcrypt windowscodecs ole32 user32 shell32 shlwapi uuid)
        if(MINGW)
            target_link_options(test_player_thumbnail_decoder PRIVATE -municode)
        endif()
        add_executable(test_player_folder_scan tests/native/test_player_folder_scan.cpp
            src/player/navigation.cpp src/player/navigation_names.cpp)
        target_compile_definitions(test_player_folder_scan PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_folder_scan PRIVATE probe_core mpr)
        add_test(NAME player_folder_scan COMMAND test_player_folder_scan)
        add_executable(test_player_share_path tests/native/test_player_share_path.cpp src/player/navigation_names.cpp)
        target_link_libraries(test_player_share_path PRIVATE probe_core)
        add_test(NAME player_share_path COMMAND test_player_share_path)
        add_executable(test_player_sidecar tests/native/test_player_sidecar.cpp)
        target_compile_definitions(test_player_sidecar PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_sidecar PRIVATE probe_core)
        add_test(NAME player_local_srt_sidecar COMMAND test_player_sidecar)
        foreach(resume_case IN ITEMS store atomic)
            set(target test_player_resume_${resume_case})
            add_executable(${target} tests/native/${target}.cpp src/player/resume_store.cpp src/player/settings_directory.cpp)
            target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _WIN32_WINNT=0x0A00)
            target_link_libraries(${target} PRIVATE probe_core bcrypt shell32 ole32 uuid)
            add_test(NAME player_resume_${resume_case} COMMAND ${target})
        endforeach()
        foreach(target IN ITEMS test_player_resume_engine test_player_rate_engine)
            add_executable(${target} EXCLUDE_FROM_ALL tests/native/${target}.cpp
                src/player/engine.cpp src/player/resume_store.cpp src/player/settings_directory.cpp
                src/player/mp4_frame_times.cpp src/player/capture.cpp)
            target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE
                _UNICODE _WIN32_WINNT=0x0A00 LP_MPV_SHA256="${player_runtime_hash}" LP_MPV_VERSION="${player_runtime_version}")
            target_link_libraries(${target} PRIVATE probe_core player_direct_url bcrypt windowscodecs ole32 user32
                gdi32 shell32 shlwapi uuid)
        endforeach()
        if(MINGW)
            target_link_options(test_player_rate_engine PRIVATE -municode)
        endif()
        add_executable(test_player_direct_url tests/native/test_player_direct_url.cpp
            tests/native/direct_url_recovery_cases.cpp)
        target_link_libraries(test_player_direct_url PRIVATE probe_core player_direct_url ws2_32)
        target_compile_definitions(test_player_direct_url PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        add_test(NAME player_direct_url COMMAND test_player_direct_url)
        add_executable(fuzz_player_direct_url_layout EXCLUDE_FROM_ALL tests/native/fuzz_player_direct_url_layout.cpp)
        target_link_libraries(fuzz_player_direct_url_layout PRIVATE probe_core player_direct_url ole32)
        target_compile_definitions(fuzz_player_direct_url_layout PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        add_executable(test_player_direct_url_engine EXCLUDE_FROM_ALL tests/native/test_player_direct_url_engine.cpp
            src/player/engine.cpp src/player/resume_store.cpp src/player/settings_directory.cpp
            src/player/mp4_frame_times.cpp src/player/capture.cpp)
        target_compile_definitions(test_player_direct_url_engine PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE
            _UNICODE _WIN32_WINNT=0x0A00 LP_MPV_SHA256="${player_runtime_hash}" LP_MPV_VERSION="${player_runtime_version}")
        target_link_libraries(test_player_direct_url_engine PRIVATE probe_core player_direct_url bcrypt windowscodecs ole32 user32
            gdi32 shell32 shlwapi uuid)
        # Real-runtime observer for the playback watchdog, signal reporting and reopen. Stage it with
        # runtime/mpv.exe beside it and generated media; see reports/pr/Local-engine-hardening.
        add_executable(test_player_engine_watchdog EXCLUDE_FROM_ALL tests/native/test_player_engine_watchdog.cpp
            src/player/engine.cpp src/player/resume_store.cpp src/player/settings_directory.cpp
            src/player/mp4_frame_times.cpp src/player/capture.cpp src/player/inspector.cpp ${player_theme_sources})
        target_include_directories(test_player_engine_watchdog PRIVATE src)
        target_compile_definitions(test_player_engine_watchdog PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE
            _UNICODE _WIN32_WINNT=0x0A00 LP_MPV_SHA256="${player_runtime_hash}" LP_MPV_VERSION="${player_runtime_version}")
        target_link_libraries(test_player_engine_watchdog PRIVATE probe_core player_direct_url bcrypt windowscodecs
            ole32 user32 gdi32 gdiplus comctl32 uxtheme shell32 shlwapi uuid)
        add_executable(test_player_audio tests/native/test_player_audio.cpp)
        target_compile_definitions(test_player_audio PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
        target_link_libraries(test_player_audio PRIVATE probe_core)
        add_test(NAME player_audio_controls COMMAND test_player_audio)
        add_executable(test_player_subtitle_language tests/native/test_player_subtitle_language.cpp)
        target_compile_definitions(test_player_subtitle_language PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
        target_link_libraries(test_player_subtitle_language PRIVATE probe_core)
        add_test(NAME player_subtitle_language COMMAND test_player_subtitle_language)
        add_executable(test_player_fine_scrub tests/native/test_player_fine_scrub.cpp)
        target_compile_definitions(test_player_fine_scrub PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
        target_link_libraries(test_player_fine_scrub PRIVATE probe_core)
        add_test(NAME player_fine_scrub COMMAND test_player_fine_scrub)
        add_executable(test_graphics_debug tests/native/test_graphics_debug.cpp)
        target_compile_definitions(test_graphics_debug PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(test_graphics_debug PRIVATE probe_core dxgi d3d11 ole32 dxguid)
        add_test(NAME graphics_debug_messages COMMAND test_graphics_debug)
        # Run explicitly with an adapter LUID on a machine with Windows Graphics Tools.
        add_executable(hw002a_debug_control tests/acceptance/Hw002aDebugControl.cpp)
        target_compile_definitions(hw002a_debug_control PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(hw002a_debug_control PRIVATE probe_core d3d11 dxgi dxguid ole32 uuid)
        add_executable(test_player_touch tests/native/test_player_touch.cpp)
        add_executable(test_player_shortcuts tests/native/test_player_shortcuts.cpp src/player/shortcuts.cpp)
        target_link_libraries(test_player_shortcuts PRIVATE probe_core)
        target_compile_definitions(test_player_shortcuts PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        add_test(NAME player_shortcut_profiles COMMAND test_player_shortcuts)
        add_executable(fuzz_player_shortcuts EXCLUDE_FROM_ALL tests/native/fuzz_player_shortcuts.cpp
            tests/native/mutate_shortcut_profiles.cpp src/player/shortcuts.cpp)
        target_link_libraries(fuzz_player_shortcuts PRIVATE probe_core)
        target_compile_definitions(fuzz_player_shortcuts PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(test_player_touch PRIVATE probe_core)
        add_test(NAME player_touch_gestures COMMAND test_player_touch)
        add_executable(test_player_capture tests/native/test_player_capture.cpp src/player/capture.cpp)
        target_compile_definitions(test_player_capture PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_capture PRIVATE probe_core windowscodecs user32 shell32 ole32 uuid)
        if(MINGW)
            target_link_options(test_player_capture PRIVATE -municode)
        endif()
        add_test(NAME player_frame_capture COMMAND test_player_capture)
        add_test(NAME player_frame_clipboard_isolated COMMAND test_player_capture --clipboard)
        set_tests_properties(player_frame_clipboard_isolated PROPERTIES SKIP_RETURN_CODE 77)
        add_executable(test_player_window_aspect tests/native/test_player_window_aspect.cpp)
        target_compile_definitions(test_player_window_aspect PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(test_player_window_aspect PRIVATE probe_core)
        add_test(NAME player_window_aspect COMMAND test_player_window_aspect)
        add_executable(test_player_chrome tests/native/test_player_chrome.cpp src/player/chrome.cpp
            ${player_theme_sources})
        target_compile_definitions(test_player_chrome PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
            _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_chrome PRIVATE probe_core gdiplus gdi32 user32 comctl32)
        add_test(NAME player_control_layout COMMAND test_player_chrome)
        add_executable(test_player_chrome_edges tests/native/test_player_chrome_edges.cpp src/player/chrome.cpp
            ${player_theme_sources})
        target_compile_definitions(test_player_chrome_edges PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE
            _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_chrome_edges PRIVATE probe_core gdiplus gdi32 user32 comctl32)
        add_test(NAME player_chrome_edges COMMAND test_player_chrome_edges)
        add_executable(test_player_picture_edges tests/native/test_player_picture_edges.cpp)
        target_compile_definitions(test_player_picture_edges PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE
            _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_picture_edges PRIVATE probe_core gdiplus)
        add_test(NAME player_picture_edges COMMAND test_player_picture_edges)
        add_executable(test_player_panel_corners tests/native/test_player_panel_corners.cpp
            ${player_theme_sources} src/player/player.rc)
        target_compile_definitions(test_player_panel_corners PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE
            _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_panel_corners PRIVATE probe_core gdiplus gdi32 user32 comctl32)
        if(MSVC)
            target_link_options(test_player_panel_corners PRIVATE /MANIFEST:NO)
        endif()
        add_test(NAME player_panel_corners COMMAND test_player_panel_corners)
        add_executable(test_player_theme_coverage tests/native/test_player_theme_coverage.cpp
            ${player_theme_sources})
        target_compile_definitions(test_player_theme_coverage PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE
            _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(test_player_theme_coverage PRIVATE probe_core gdiplus gdi32 user32 comctl32)
        add_test(NAME player_theme_coverage COMMAND test_player_theme_coverage)
        add_executable(test_mf_sample_pixels tests/native/test_mf_sample_pixels.cpp)
        target_compile_definitions(test_mf_sample_pixels PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
        target_link_libraries(test_mf_sample_pixels PRIVATE probe_core mfplat mfuuid ole32 bcrypt)
        add_test(NAME mf_sample_pixels COMMAND test_mf_sample_pixels)
        add_test(NAME vpl_help COMMAND vpl_probe --help)
        add_test(NAME mf_help COMMAND mf_probe --help)
        add_test(NAME mf_reader_help COMMAND mf_reader_probe --help)
        add_test(NAME mf_reader_invalid_format COMMAND mf_reader_probe missing.mp4 h264 RGB32 16)
        set_tests_properties(mf_reader_invalid_format PROPERTIES WILL_FAIL TRUE)
        add_test(NAME vpl_invalid_mode COMMAND vpl_probe unknown avc missing missing 16 other)
        set_tests_properties(vpl_invalid_mode PROPERTIES WILL_FAIL TRUE)
        add_test(NAME probe_help COMMAND decode_probe --help)
        add_test(NAME bad_dimensions COMMAND decode_probe profiles --adapter 00000000:00000000 --width -1 --height 48)
        set_tests_properties(bad_dimensions PROPERTIES WILL_FAIL TRUE)
    endif()
endif()
