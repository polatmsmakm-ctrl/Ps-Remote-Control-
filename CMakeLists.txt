cmake_minimum_required(VERSION 3.20)
project(NightLink VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# The Remote Play protocol: chiaki-ng's library (AGPL-3.0), library only.
# Everything the user sees is in src/.
# ---------------------------------------------------------------------------
set(NL_CHIAKI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/chiaki-ng" CACHE PATH "chiaki-ng source tree")
if(NOT EXISTS "${NL_CHIAKI_DIR}/lib/CMakeLists.txt")
	message(FATAL_ERROR "chiaki-ng is missing. Run: git submodule update --init --recursive")
endif()

set(CHIAKI_ENABLE_GUI OFF CACHE BOOL "" FORCE)
set(CHIAKI_ENABLE_CLI OFF CACHE BOOL "" FORCE)
set(CHIAKI_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(CHIAKI_ENABLE_ANDROID OFF CACHE BOOL "" FORCE)
set(CHIAKI_ENABLE_BOREALIS OFF CACHE BOOL "" FORCE)
set(CHIAKI_ENABLE_SETSU OFF CACHE STRING "" FORCE)
set(CHIAKI_ENABLE_STEAMDECK_NATIVE OFF CACHE STRING "" FORCE)
set(CHIAKI_ENABLE_STEAM_SHORTCUT OFF CACHE BOOL "" FORCE)
set(CHIAKI_ENABLE_SPEEX OFF CACHE STRING "" FORCE)
set(CHIAKI_ENABLE_FFMPEG_DECODER ON CACHE STRING "" FORCE)
set(CHIAKI_ENABLE_PI_DECODER OFF CACHE STRING "" FORCE)
set(CHIAKI_LIB_ENABLE_OPUS ON CACHE BOOL "" FORCE)
add_subdirectory("${NL_CHIAKI_DIR}" chiaki-ng EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# Dear ImGui (MIT) for the interface, SDL2 for the window, audio and pads.
# ---------------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(imgui
	GIT_REPOSITORY https://github.com/ocornut/imgui.git
	GIT_TAG v1.91.9b
	GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(imgui)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2>=2.0.18)
pkg_check_modules(NLFF REQUIRED IMPORTED_TARGET libavcodec libavutil libswscale)
pkg_check_modules(NLJSON REQUIRED IMPORTED_TARGET json-c)

add_library(nl_imgui STATIC
	${imgui_SOURCE_DIR}/imgui.cpp
	${imgui_SOURCE_DIR}/imgui_draw.cpp
	${imgui_SOURCE_DIR}/imgui_tables.cpp
	${imgui_SOURCE_DIR}/imgui_widgets.cpp
	${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
	${imgui_SOURCE_DIR}/backends/imgui_impl_sdl2.cpp
	${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer2.cpp)
target_include_directories(nl_imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${imgui_SOURCE_DIR}/misc/cpp)
target_link_libraries(nl_imgui PUBLIC PkgConfig::SDL2)

set(NL_SOURCES
	src/main.cpp
	src/app.cpp
	src/config.cpp
	src/psn_login.cpp
	src/consoles.cpp
	src/stream.cpp
	src/input.cpp
	src/theme.cpp)
if(WIN32)
	list(APPEND NL_SOURCES assets/app.rc)
endif()

add_executable(nightlink ${NL_SOURCES})
target_compile_definitions(nightlink PRIVATE NL_VERSION="${PROJECT_VERSION}")
target_link_libraries(nightlink PRIVATE chiaki-lib nl_imgui PkgConfig::SDL2 PkgConfig::NLFF PkgConfig::NLJSON)
if(TARGET CURL::libcurl_static)
	target_link_libraries(nightlink PRIVATE CURL::libcurl_static)
elseif(TARGET CURL::libcurl)
	target_link_libraries(nightlink PRIVATE CURL::libcurl)
else()
	find_package(CURL REQUIRED)
	target_link_libraries(nightlink PRIVATE CURL::libcurl)
endif()
if(WIN32)
	set_target_properties(nightlink PROPERTIES WIN32_EXECUTABLE TRUE OUTPUT_NAME PSRemoteControl)
	target_link_libraries(nightlink PRIVATE ws2_32 iphlpapi)
endif()
