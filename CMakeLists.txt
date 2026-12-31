cmake_minimum_required(VERSION 3.20)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" LILITH_VERSION_RAW)
string(STRIP "${LILITH_VERSION_RAW}" LILITH_VERSION_VALUE)
project(Lilith VERSION ${LILITH_VERSION_VALUE} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(LILITH_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(LILITH_BUILD_GUI "Build the Lilith Dear ImGui desktop launcher" ON)

function(lilith_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
        if(LILITH_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
        if(LILITH_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

include(CTest)

add_library(lilith_core STATIC
    src/lilith_scaffold.cpp
    src/lilith_json.cpp
    src/lilith_config.cpp
    src/lilith_env.cpp
    src/lilith_runner.cpp
    src/lilith_diag.cpp
    src/lilith_import.cpp
    src/lilith_i18n.cpp
    src/lilith_compat_ini.cpp
    src/lilith_update.cpp
    src/lilith_multiplayer.cpp
    src/lilith_preflight.cpp
    src/lilith_mods.cpp
    src/lilith_market.cpp
    src/lilith_shaders.cpp
    src/lilith_benchmark.cpp
    src/lilith_selftest.cpp
)
if(WIN32)
    target_link_libraries(lilith_core PUBLIC winhttp shell32 d3d12 dxgi)
endif()
target_include_directories(lilith_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_definitions(lilith_core PUBLIC
    LILITH_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    LILITH_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    LILITH_VERSION_PATCH=${PROJECT_VERSION_PATCH}
    LILITH_VERSION_STRING="${PROJECT_VERSION}"
    LILITH_LICENSE="GPL-3.0-or-later"
)
lilith_enable_warnings(lilith_core)

if(LILITH_BUILD_GUI)
    include(FetchContent)

    find_package(SDL3 3.2 CONFIG QUIET)
    if(NOT SDL3_FOUND AND UNIX AND NOT APPLE)
        find_package(X11 QUIET)
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(LILITH_WAYLAND QUIET wayland-client)
        endif()
        if(NOT X11_FOUND AND NOT LILITH_WAYLAND_FOUND)
            message(STATUS "Lilith: skipping target 'lilith' (neither SDL3 nor X11/Wayland dev headers found)")
            set(LILITH_BUILD_GUI OFF)
        endif()
    endif()
endif()

if(LILITH_BUILD_GUI)
    if(NOT SDL3_FOUND)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
        set(SDL_TESTS OFF CACHE BOOL "" FORCE)
        set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            SDL3
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG f6864924f76e1a0b4abaefc76ae2ed22b1a8916e # release-3.2.8
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(SDL3)
    endif()

    FetchContent_Declare(
        imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG f5befd2d29e66809cd1110a152e375a7f1981f06 # v1.91.9b
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(imgui)

    add_library(lilith_imgui STATIC
        "${imgui_SOURCE_DIR}/imgui.cpp"
        "${imgui_SOURCE_DIR}/imgui_draw.cpp"
        "${imgui_SOURCE_DIR}/imgui_tables.cpp"
        "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
        "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
        "${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp"
    )
    target_include_directories(lilith_imgui SYSTEM PUBLIC
        "${imgui_SOURCE_DIR}"
        "${imgui_SOURCE_DIR}/backends"
    )
    target_link_libraries(lilith_imgui PUBLIC SDL3::SDL3)

    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/lilith.desktop.in"
        "${CMAKE_CURRENT_BINARY_DIR}/lilith.desktop"
        @ONLY
    )

    set(LILITH_SOURCES
        src/main.cpp
    )
    if(WIN32)
        set(LILITH_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/lilith-launcher.ico")
        configure_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/lilith.rc.in"
            "${CMAKE_CURRENT_BINARY_DIR}/lilith.rc"
            @ONLY
        )
        list(APPEND LILITH_SOURCES
            "${CMAKE_CURRENT_BINARY_DIR}/lilith.rc"
            "${CMAKE_CURRENT_SOURCE_DIR}/lilith.manifest"
        )
    endif()

    add_executable(lilith ${LILITH_SOURCES})
    set_target_properties(lilith PROPERTIES OUTPUT_NAME "lilith-launcher")
    if(WIN32)
        set_target_properties(lilith PROPERTIES WIN32_EXECUTABLE TRUE)
        if(MSVC)
            target_link_options(lilith PRIVATE /ENTRY:mainCRTStartup)
        endif()
    endif()
    target_link_libraries(lilith PRIVATE
        lilith_core
        lilith_imgui
        SDL3::SDL3
    )
    get_target_property(_lilith_sdl3_includes SDL3::SDL3 INTERFACE_INCLUDE_DIRECTORIES)
    if(_lilith_sdl3_includes)
        target_include_directories(lilith SYSTEM PRIVATE ${_lilith_sdl3_includes})
    endif()
    lilith_enable_warnings(lilith)
endif()

if(BUILD_TESTING)
    add_executable(test_lilith_scaffold tests/test_lilith_scaffold.cpp)
    target_link_libraries(test_lilith_scaffold PRIVATE lilith_core)
    lilith_enable_warnings(test_lilith_scaffold)
    add_test(NAME test_lilith_scaffold COMMAND test_lilith_scaffold)
endif()
