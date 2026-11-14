cmake_minimum_required(VERSION 3.20)
project(claude LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

if(MSVC)
    add_compile_options(/W4 /permissive- /MP /utf-8 /Zc:__cplusplus)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    add_link_options(/DEBUG:NONE)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

include(FetchContent)

# ---------------------------------------------------------------- ImGui
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/imgui/imgui.cpp")
    set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor/imgui")
    message(STATUS "claude: using vendored imgui at ${IMGUI_DIR}")
else()
    FetchContent_Declare(imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG        v1.90.9
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(imgui)
    set(IMGUI_DIR "${imgui_SOURCE_DIR}")
    message(STATUS "claude: fetched imgui into ${IMGUI_DIR}")
endif()

set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp)

# ---------------------------------------------------------------- json
set(JSON_INCLUDE "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/json/include/nlohmann/json.hpp")
    set(JSON_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/json/include")
else()
    FetchContent_Declare(nlohmann_json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG        v3.11.3
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(nlohmann_json)
endif()

# ---------------------------------------------------------------- Lua 5.4
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/lua54/lua.h")
    set(LUA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor/lua54")
    file(GLOB LUA_SOURCES ${LUA_DIR}/*.c)
else()
    FetchContent_Declare(lua54
        URL      https://www.lua.org/ftp/lua-5.4.7.tar.gz)
    FetchContent_GetProperties(lua54)
    if(NOT lua54_POPULATED)
        FetchContent_Populate(lua54)
    endif()
    set(LUA_DIR "${lua54_SOURCE_DIR}/src")
    file(GLOB LUA_SOURCES ${LUA_DIR}/*.c)
endif()

list(FILTER LUA_SOURCES EXCLUDE REGEX "/lua\\.c$")
list(FILTER LUA_SOURCES EXCLUDE REGEX "/luac\\.c$")
list(FILTER LUA_SOURCES EXCLUDE REGEX "/onelua\\.c$")

add_library(lua54 STATIC ${LUA_SOURCES})
target_include_directories(lua54 PUBLIC ${LUA_DIR})
if(MSVC)
    target_compile_definitions(lua54 PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# ---------------------------------------------------------------- core
file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

add_executable(claude WIN32 ${CORE_SOURCES} ${IMGUI_SOURCES})
set_target_properties(claude PROPERTIES OUTPUT_NAME "claude")

target_include_directories(claude PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends)

if(JSON_INCLUDE)
    target_include_directories(claude PRIVATE "${JSON_INCLUDE}")
else()
    target_link_libraries(claude PRIVATE nlohmann_json::nlohmann_json)
endif()

target_link_libraries(claude PRIVATE
    lua54
    d3d11
    dxgi
    dwmapi
    d3dcompiler
    user32
    gdi32)

target_compile_definitions(claude PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00)

if(MSVC)
    target_compile_options(claude PRIVATE /EHsc)
    set_target_properties(claude PROPERTIES
        LINK_FLAGS "/SUBSYSTEM:WINDOWS")
endif()

# The menu assets live next to the executable: the font, the paint kit table and
# the thumbnails tools/fetch_skins.py writes. load_fonts() and paintkits::load()
# both fall back to a usable state when a file is missing, so this copy is not
# fatal — it is just the difference between a menu with pictures and one without.
add_custom_command(TARGET claude POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/res"
            "$<TARGET_FILE_DIR:claude>/res"
    COMMENT "claude: staging res/")

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/src" FILES ${CORE_SOURCES})
