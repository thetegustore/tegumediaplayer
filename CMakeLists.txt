cmake_minimum_required(VERSION 3.25)

# Install destinations under the player's folder, such as ./licenses outside the SDK, are normalized
if(POLICY CMP0177)
	cmake_policy(SET CMP0177 NEW)
endif()

# The version comes from version.txt: major.minor.patch, then nothing for a release, -dev for the
# builds between releases, or -beta.N or -rc.N for a prerelease. See RELEASING.md.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/version.txt" tegu_version_full LIMIT_COUNT 1)
string(STRIP "${tegu_version_full}" tegu_version_full)
if(NOT tegu_version_full MATCHES "^([0-9]+\\.[0-9]+\\.[0-9]+)(-(dev|beta\\.[0-9]+|rc\\.[0-9]+))?$")
	message(FATAL_ERROR "version.txt must hold a version such as 1.2.3, 1.2.3-dev, 1.2.3-beta.1 or 1.2.3-rc.1, not \"${tegu_version_full}\"")
endif()
set(tegu_version "${CMAKE_MATCH_1}")
set(tegu_stage "${CMAKE_MATCH_3}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS version.txt)

# The stage as the player compares versions: dev, beta and rc builds come before the release
set(tegu_stage_kind 3)
set(tegu_stage_number 0)
set(tegu_file_flags 0) # the exe's file properties, which Explorer shows as a prerelease
if(NOT tegu_stage STREQUAL "")
	set(tegu_file_flags VS_FF_PRERELEASE)
endif()
if(tegu_stage STREQUAL "dev")
	set(tegu_stage_kind 0)
elseif(tegu_stage MATCHES "^beta\\.([0-9]+)$")
	set(tegu_stage_kind 1)
	set(tegu_stage_number ${CMAKE_MATCH_1})
elseif(tegu_stage MATCHES "^rc\\.([0-9]+)$")
	set(tegu_stage_kind 2)
	set(tegu_stage_number ${CMAKE_MATCH_1})
endif()

project(tegumediaplayer VERSION ${tegu_version} LANGUAGES C CXX RC)

# What the player shows as its version. A dev build adds the commit it was configured at, which a
# release doesn't need.
set(tegu_version_display "${tegu_version_full}")
if(tegu_stage STREQUAL "dev")
	find_package(Git QUIET)
	if(GIT_FOUND)
		execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --short=7 HEAD
			WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
			OUTPUT_VARIABLE tegu_commit OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE tegu_commit_result ERROR_QUIET)
		execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --git-path logs/HEAD
			WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
			OUTPUT_VARIABLE tegu_commit_log OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
		if(tegu_commit_result EQUAL 0 AND NOT tegu_commit STREQUAL "")
			string(APPEND tegu_version_display "+${tegu_commit}")
			# The reflog changes with each commit and checkout, so the hash follows them
			if(tegu_commit_log)
				cmake_path(ABSOLUTE_PATH tegu_commit_log BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
				set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${tegu_commit_log}")
			endif()
		endif()
	endif()
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT MSVC)
	message(FATAL_ERROR "Tegu Media Player builds with MSVC or clang-cl")
endif()

# Source file paths that end up in the binaries, such as in libopenmpt's source locations, are written
# relative to the source and build folders, so they don't hold the paths of the machine that built them
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
	add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/clang:-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.>"
		"$<$<COMPILE_LANGUAGE:C,CXX>:/clang:-ffile-prefix-map=${CMAKE_BINARY_DIR}=.>")
else()
	add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/d1trimfile:${CMAKE_SOURCE_DIR}/>"
		"$<$<COMPILE_LANGUAGE:C,CXX>:/d1trimfile:${CMAKE_BINARY_DIR}/>")
endif()

# Catches reads and writes of freed or out-of-bounds memory, at a cost in speed
option(TEGU_SANITIZE "Build with AddressSanitizer" OFF)
if(TEGU_SANITIZE)
	add_compile_options(/fsanitize=address /Zi)
	add_link_options(/DEBUG /INCREMENTAL:NO)
endif()

# FFmpeg comes as a prebuilt shared package with include, lib and bin folders
set(TEGU_FFMPEG_DIR "${CMAKE_SOURCE_DIR}/third_party/ffmpeg" CACHE PATH "Prebuilt shared FFmpeg package")
if(NOT EXISTS "${TEGU_FFMPEG_DIR}/include/libavcodec/avcodec.h")
	message(FATAL_ERROR "FFmpeg not found in ${TEGU_FFMPEG_DIR}. Run tools/fetch_ffmpeg.ps1 first.")
endif()

set(generated_dir "${CMAKE_BINARY_DIR}/generated")

# JSON for the settings file, from the release archive nlohmann/json publishes for CMake
include(FetchContent)
FetchContent_Declare(nlohmann_json
	URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
	URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
	SYSTEM)
FetchContent_MakeAvailable(nlohmann_json)

# XML for XSPF playlists, from the release archive of pugixml
FetchContent_Declare(pugixml
	URL https://github.com/zeux/pugixml/releases/download/v1.16/pugixml-1.16.tar.gz
	URL_HASH SHA256=4cee1ca4aad395170f4c7a07824f3bdd41f28316c6e1e1090a1425b278ec0b4b
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
	SYSTEM)
set(PUGIXML_INSTALL OFF)
FetchContent_MakeAvailable(pugixml)

# zlib, which libmysofa and the VGM plugin use, libmysofa, which reads AES69 SOFA HRTF sets, and
# pffft, whose FFTs the headphone convolution uses
FetchContent_Declare(zlib
	URL https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.xz
	URL_HASH SHA256=38ef96b8dfe510d42707d9c781877914792541133e1870841463bfa73f883e32
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
	SYSTEM
	EXCLUDE_FROM_ALL
	OVERRIDE_FIND_PACKAGE)
set(ZLIB_BUILD_EXAMPLES OFF)
set(SKIP_INSTALL_ALL ON)
FetchContent_MakeAvailable(zlib)
add_library(ZLIB::ZLIB ALIAS zlibstatic)
target_compile_options(zlibstatic PRIVATE /w)

FetchContent_Declare(libmysofa
	URL https://github.com/hoene/libmysofa/archive/refs/tags/v1.3.5.tar.gz
	URL_HASH SHA256=f29508c335c83d8703f943ffc9ca783ac39aca84e851357f13a55af0f8143137
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
	SOURCE_SUBDIR non_existent)
FetchContent_Declare(pffft
	URL https://github.com/marton78/pffft/archive/1a5fdb55364f89fae5ffa1ba904ed30cae39af1a.tar.gz
	URL_HASH SHA256=34571b340c404f3abc54729fb56fab09722a819941cc0984784c0751420696f4
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
	SOURCE_SUBDIR non_existent)
FetchContent_MakeAvailable(libmysofa pffft)

# The bundled HRTF set: the Neumann KU 100 measured by TH Köln on a 2702-point Lebedev grid, which
# covers the whole sphere
FetchContent_Declare(thk_ku100
	URL "https://zenodo.org/records/3928297/files/HRIR_L2702.sofa?download=1"
	URL_HASH SHA256=d33e675d20f5456426bf79560187122e4278fecb5aaa1b2608f1727acb91e974
	DOWNLOAD_NAME HRIR_L2702.sofa
	DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_MakeAvailable(thk_ku100)
set(default_hrtf_file "${thk_ku100_SOURCE_DIR}/HRIR_L2702.sofa")

# libmysofa compiled directly as a static library against our zlib (its own CMake file invokes nuget
# on MSVC). The player reads, looks up and interpolates responses with it, and resamples and
# normalizes them itself, so libmysofa's own open, resampling and loudness files stay out.
set(CPACK_PACKAGE_VERSION_MAJOR 1)
set(CPACK_PACKAGE_VERSION_MINOR 3)
set(CPACK_PACKAGE_VERSION_PATCH 5)
configure_file("${libmysofa_SOURCE_DIR}/src/config.h.in" "${generated_dir}/mysofa/config.h")
file(CONFIGURE OUTPUT "${generated_dir}/mysofa/mysofa_export.h" CONTENT "#pragma once\n#define MYSOFA_EXPORT\n")
add_library(tegu_mysofa STATIC
	"${libmysofa_SOURCE_DIR}/src/hrtf/reader.c"
	"${libmysofa_SOURCE_DIR}/src/hdf/superblock.c"
	"${libmysofa_SOURCE_DIR}/src/hdf/dataobject.c"
	"${libmysofa_SOURCE_DIR}/src/hdf/btree.c"
	"${libmysofa_SOURCE_DIR}/src/hdf/fractalhead.c"
	"${libmysofa_SOURCE_DIR}/src/hdf/gunzip.c"
	"${libmysofa_SOURCE_DIR}/src/hdf/gcol.c"
	"${libmysofa_SOURCE_DIR}/src/hrtf/check.c"
	"${libmysofa_SOURCE_DIR}/src/hrtf/spherical.c"
	"${libmysofa_SOURCE_DIR}/src/hrtf/lookup.c"
	"${libmysofa_SOURCE_DIR}/src/hrtf/tools.c"
	"${libmysofa_SOURCE_DIR}/src/hrtf/kdtree.c"
	"${libmysofa_SOURCE_DIR}/src/hrtf/neighbors.c"
	"${libmysofa_SOURCE_DIR}/src/hrtf/interpolate.c")
set_target_properties(tegu_mysofa PROPERTIES C_STANDARD 99)
target_compile_definitions(tegu_mysofa PRIVATE _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)
target_compile_options(tegu_mysofa PRIVATE /w)
target_include_directories(tegu_mysofa SYSTEM
	PUBLIC "${libmysofa_SOURCE_DIR}/src/hrtf" "${generated_dir}/mysofa"
	PRIVATE "${libmysofa_SOURCE_DIR}/src")
target_link_libraries(tegu_mysofa PRIVATE ZLIB::ZLIB)

# PFFFT single-precision SIMD FFT for uniformly partitioned HRTF convolution
add_library(tegu_pffft STATIC
	"${pffft_SOURCE_DIR}/src/pffft.c"
	"${pffft_SOURCE_DIR}/src/pffft_common.c")
set_target_properties(tegu_pffft PROPERTIES C_STANDARD 99)
target_compile_definitions(tegu_pffft
	PUBLIC PFFFT_STATIC_DEFINE
	PRIVATE _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES PFFFT_SCALVEC_ENABLED=1)
target_compile_options(tegu_pffft PRIVATE /w)
target_include_directories(tegu_pffft SYSTEM
	PUBLIC "${pffft_SOURCE_DIR}/include"
	PRIVATE "${pffft_SOURCE_DIR}/src" "${pffft_SOURCE_DIR}/include/pffft")

# The bundled HRTF set, in every program that links tegu_core
file(CONFIGURE OUTPUT "${generated_dir}/default_hrtf.rc" CONTENT "#include \"${CMAKE_SOURCE_DIR}/res/resource.h\"

IDR_DEFAULT_HRTF RCDATA \"${default_hrtf_file}\"
")

# The about window shows the libraries' license texts from where each library keeps its own
file(CONFIGURE OUTPUT "${generated_dir}/licenses.rc" CONTENT "#include \"resource.h\"

IDR_LICENSE_NLOHMANN_JSON RCDATA \"${nlohmann_json_SOURCE_DIR}/LICENSE.MIT\"
IDR_LICENSE_PUGIXML RCDATA \"${pugixml_SOURCE_DIR}/LICENSE.md\"
IDR_LICENSE_LIBMYSOFA RCDATA \"${libmysofa_SOURCE_DIR}/LICENSE\"
IDR_LICENSE_PFFFT RCDATA \"${pffft_SOURCE_DIR}/LICENSE.txt\"
IDR_LICENSE_ZLIB RCDATA \"${zlib_SOURCE_DIR}/LICENSE\"
IDR_LICENSE_THK_KU100 RCDATA \"${CMAKE_SOURCE_DIR}/res/licenses/th-koeln-ku100.txt\"
IDR_LICENSE_KDTREE RCDATA \"${CMAKE_SOURCE_DIR}/res/licenses/kdtree.txt\"
")

# The file types tools/register_file_types.ps1 registers. The player opens the playlist types itself,
# and the FFmpeg plugin declares the audio and video types.
set(media_types_file "${CMAKE_SOURCE_DIR}/res/media_types.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${media_types_file}")
file(READ "${media_types_file}" media_types_json)
set(media_type_arrays "")
foreach(kind IN ITEMS playlist)
	string(JSON count LENGTH "${media_types_json}" ${kind})
	math(EXPR last "${count} - 1")
	set(quoted "")
	foreach(i RANGE ${last})
		string(JSON extension GET "${media_types_json}" ${kind} ${i})
		list(APPEND quoted "\"${extension}\"")
	endforeach()
	list(JOIN quoted ", " quoted)
	string(APPEND media_type_arrays "inline constexpr std::string_view ${kind}_extensions_list[] = {${quoted}};\n")
endforeach()
file(CONFIGURE OUTPUT "${generated_dir}/media_type_lists.hpp" CONTENT "#pragma once\n\n#include <string_view>\n\nnamespace tegu {\n\n${media_type_arrays}\n}\n")

# The text the player shows, from the string files of its one language. The resource compiler ends
# each string with a null, which ui_string() promises. Target options don't reach the resource
# compiler, so the flag goes in the flags of every resource.
string(APPEND CMAKE_RC_FLAGS " /n")
set(strings_dir "${generated_dir}/strings")

# Writes the string table of the JSON files in the folder at build time, with IDs from first_id. Only
# a new or removed file runs CMake again.
function(tegu_string_table strings_dir first_id rc_file header_file)
	file(GLOB files CONFIGURE_DEPENDS "${strings_dir}/*.json")
	add_custom_command(
		OUTPUT "${rc_file}" "${header_file}"
		COMMAND "${CMAKE_COMMAND}" "-DSTRINGS_DIR=${strings_dir}" "-DFIRST_ID=${first_id}" "-DRC_FILE=${rc_file}" "-DHEADER_FILE=${header_file}"
			-P "${CMAKE_SOURCE_DIR}/tools/string_table.cmake"
		DEPENDS ${files} "${CMAKE_SOURCE_DIR}/tools/string_table.cmake"
		COMMENT "Writing the string table of ${strings_dir}"
		VERBATIM)
endfunction()
tegu_string_table("${CMAKE_SOURCE_DIR}/res/strings/en" 1 "${strings_dir}/ui_strings.rc" "${strings_dir}/ui_strings.hpp")

# FFmpeg's headers, with the owning pointers of plugins/ffmpeg/ffmpeg.hpp, and its libraries, for the
# FFmpeg plugin and the tests that compare with FFmpeg. The DLLs' names, which carry their major
# versions, come from the package's .def files.
set(ffmpeg_libs avformat avcodec avutil swresample swscale)
set(ffmpeg_dll_paths "")
add_library(tegu_ffmpeg INTERFACE)
target_include_directories(tegu_ffmpeg SYSTEM INTERFACE "${TEGU_FFMPEG_DIR}/include")
target_include_directories(tegu_ffmpeg INTERFACE "${CMAKE_SOURCE_DIR}/plugins")
foreach(lib IN LISTS ffmpeg_libs)
	file(GLOB def "${TEGU_FFMPEG_DIR}/lib/${lib}-*.def")
	list(LENGTH def def_count)
	if(NOT def_count EQUAL 1)
		message(FATAL_ERROR "Expected one ${lib}-*.def in ${TEGU_FFMPEG_DIR}/lib")
	endif()
	get_filename_component(dll_name "${def}" NAME_WE)
	list(APPEND ffmpeg_dll_paths "${TEGU_FFMPEG_DIR}/bin/${dll_name}.dll")
	target_link_libraries(tegu_ffmpeg INTERFACE "${TEGU_FFMPEG_DIR}/lib/${lib}.lib")
endforeach()

# Plain macros, so the resource compiler can read them too
file(CONFIGURE OUTPUT "${generated_dir}/version.hpp" CONTENT "#pragma once

#define TEGU_VERSION_MAJOR ${PROJECT_VERSION_MAJOR}
#define TEGU_VERSION_MINOR ${PROJECT_VERSION_MINOR}
#define TEGU_VERSION_PATCH ${PROJECT_VERSION_PATCH}
#define TEGU_VERSION_STAGE ${tegu_stage_kind}
#define TEGU_VERSION_STAGE_NUMBER ${tegu_stage_number}
#define TEGU_VERSION_STRING \"${tegu_version_display}\"
#define TEGU_VERSION_FILE_FLAGS ${tegu_file_flags}
")

# Shaders compile to headers with fxc from the Windows SDK
find_program(FXC fxc HINTS "$ENV{WindowsSdkVerBinPath}x64" REQUIRED)
set(shader_dir "${CMAKE_SOURCE_DIR}/src/video/shaders")
set(shader_headers "")
foreach(entry IN ITEMS
		quad:vs_main:vs_4_0
		convert:ps_convert_semiplanar:ps_4_0
		convert:ps_convert_planar:ps_4_0
		convert:ps_convert_rgb:ps_4_0
		scale:ps_scale:ps_4_0
		scale:ps_picture:ps_4_0)
	string(REPLACE ":" ";" entry "${entry}")
	list(GET entry 0 file)
	list(GET entry 1 name)
	list(GET entry 2 profile)
	set(header "${generated_dir}/shaders/${name}.h")
	add_custom_command(
		OUTPUT "${header}"
		COMMAND "${FXC}" /nologo /O3 /T ${profile} /E ${name} /Vn g_${name} /Fh "${header}" "${shader_dir}/${file}.hlsl"
		DEPENDS "${shader_dir}/${file}.hlsl" "${shader_dir}/quad.hlsli"
		COMMENT "Compiling shader ${name}"
		VERBATIM)
	list(APPEND shader_headers "${header}")
endforeach()

function(tegu_target_defaults target)
	target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
	target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
endfunction()

# Everything but the window: playback, decoding, audio output and video rendering
add_library(tegu_core STATIC
	src/audio/ambisonics.cpp
	src/audio/audio_devices.cpp
	src/audio/capture_output.cpp
	src/audio/channel_mix.cpp
	src/audio/convolver.cpp
	src/audio/crossfeed.cpp
	src/audio/crossover.cpp
	src/audio/exclusive_format.cpp
	src/audio/hrtf.cpp
	src/audio/hrtf_loader.cpp
	src/audio/peak_limiter.cpp
	src/audio/resampler.cpp
	src/audio/spatial_objects.cpp
	src/audio/speaker_layout.cpp
	src/audio/time_stretch.cpp
	src/audio/wasapi_output.cpp
	src/export/audio_export.cpp
	src/export/export_formats.cpp
	src/export/export_job.cpp
	src/export/plugin_encoder.cpp
	src/export/plugin_pcm_source.cpp
	src/player/audio_frame_merger.cpp
	src/player/clock.cpp
	src/player/folder_cover.cpp
	src/player/media_describer.cpp
	src/player/media_types.cpp
	src/player/player.cpp
	src/player/player_audio.cpp
	src/player/player_export.cpp
	src/player/player_present.cpp
	src/player/replay_gain.cpp
	src/plugins/audio_tap.cpp
	src/plugins/file_handlers.cpp
	src/plugins/plugin_catalog.cpp
	src/plugins/plugin_media_info.cpp
	src/plugins/plugin_host.cpp
	src/plugins/plugin_process.cpp
	src/plugins/plugin_protocol.cpp
	src/plugins/plugin_settings.cpp
	src/plugins/plugin_source.cpp
	src/plugins/plugin_visualizer.cpp
	src/plugins/shared_ring.cpp
	src/plugins/shared_texture.cpp
	src/plugins/shared_video_frames.cpp
	src/util/file_bytes.cpp
	src/util/file_uri.cpp
	src/util/line_ends.cpp
	src/util/number_format.cpp
	src/util/number_steps.cpp
	src/util/number_text.cpp
	src/util/picture_bytes.cpp
	src/util/png_file.cpp
	src/util/power_request.cpp
	src/util/resource_text.cpp
	src/util/text_compare.cpp
	src/util/time_text.cpp
	src/util/ui_string.cpp
	src/util/utf8.cpp
	src/video/chroma_siting.cpp
	src/video/color_matrix.cpp
	src/video/d3d11_device.cpp
	src/video/display_color.cpp
	src/video/h273.cpp
	src/video/renderer.cpp
	src/video/renderer_convert.cpp
	src/video/renderer_output.cpp
	src/video/video_format.cpp
	"${strings_dir}/ui_strings.hpp"
	${shader_headers})
tegu_target_defaults(tegu_core)
target_include_directories(tegu_core PUBLIC src include "${strings_dir}" PRIVATE "${generated_dir}" res)

# Each program that links the core gets the string table and the bundled default HRTF. They compile
# once, and the libraries that link the core don't take them in.
add_library(tegu_core_resources OBJECT "${strings_dir}/ui_strings.rc" "${generated_dir}/default_hrtf.rc")
target_sources(tegu_core INTERFACE "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:$<TARGET_OBJECTS:tegu_core_resources>>")
target_link_libraries(tegu_core
	PUBLIC d3d11 dxgi avrt ole32 shlwapi windowscodecs
	PRIVATE tegu_mysofa tegu_pffft)

# The player's windows, menus, settings and playlists, for the application and its tests
add_library(tegu_app STATIC
	src/app/control_bar.cpp
	src/app/control_bar_paint.cpp
	src/app/export/export_window.cpp
	src/app/file_dialog.cpp
	src/app/gdi.cpp
	src/app/icon_pixels.cpp
	src/app/icons.cpp
	src/app/key_bindings.cpp
	src/app/main_menu.cpp
	src/app/main_window.cpp
	src/app/about/about_window.cpp
	src/app/about/third_party.cpp
	src/app/media_info/group_list.cpp
	src/app/media_info/info_tabs.cpp
	src/app/media_info/list_tab.cpp
	src/app/media_info/media_info_window.cpp
	src/app/media_info/tabs/codec_tab.cpp
	src/app/media_info/tabs/general_tab.cpp
	src/app/media_info/tabs/metadata_tab.cpp
	src/app/media_info/tabs/statistics_tab.cpp
	src/app/open_with_prompt.cpp
	src/app/options/option_rows.cpp
	src/app/options/options_pages.cpp
	src/app/options/options_window.cpp
	src/app/options/pages/audio_page.cpp
	src/app/options/pages/general_page.cpp
	src/app/options/pages/playback_page.cpp
	src/app/options/pages/playlist_page.cpp
	src/app/options/pages/plugin_settings_page.cpp
	src/app/options/pages/plugins_page.cpp
	src/app/options/pages/video_page.cpp
	src/app/owned_window.cpp
	src/app/playlist/playlist_panel.cpp
	src/app/playlist/playlist_panel_paint.cpp
	src/app/theme/dark_menu_bar.cpp
	src/app/theme/dark_mode.cpp
	src/app/theme/palette.cpp
	src/app/theme/window_theme.cpp
	src/app/speed_steps.cpp
	src/app/ui_font.cpp
	src/app/volume_steps.cpp
	src/app/window_text.cpp
	src/app/windows_check.cpp
	src/settings/app_data.cpp
	src/settings/app_state.cpp
	src/settings/app_state_file.cpp
	src/settings/json_file.cpp
	src/playlist/folder_files.cpp
	src/playlist/formats/m3u.cpp
	src/playlist/formats/xspf.cpp
	src/playlist/playlist.cpp
	src/playlist/playlist_file.cpp
	src/settings/settings_file.cpp
	src/update/release.cpp
	src/update/release_fetch.cpp)
tegu_target_defaults(tegu_app)
target_include_directories(tegu_app PRIVATE "${generated_dir}" res)
target_link_libraries(tegu_app
	PUBLIC tegu_core nlohmann_json::nlohmann_json pugixml::pugixml comctl32 dwmapi gdiplus shell32 shlwapi uxtheme winhttp
	PRIVATE tegu_mysofa ZLIB::ZLIB)

# The resource compiler doesn't report the files a script pulls in, so a new icon wouldn't rebuild
# the programs without this
set_source_files_properties(res/app.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/app.ico")

# The player application
add_executable(tegumediaplayer WIN32
	src/main.cpp
	res/app.manifest
	res/app.rc
	"${generated_dir}/licenses.rc")
tegu_target_defaults(tegumediaplayer)
target_include_directories(tegumediaplayer PRIVATE "${generated_dir}" res)
target_link_libraries(tegumediaplayer PRIVATE tegu_app)

option(TEGU_TESTS "Build the tests and the benchmarks" ON)
set(programs tegumediaplayer)
if(TEGU_TESTS)
	# Seek and open timings through the player's public interface
	add_executable(tegu_seek_bench bench/seek_bench.cpp bench/memory_report.cpp bench/reference_audio.cpp res/app.manifest)
	tegu_target_defaults(tegu_seek_bench)
	target_link_libraries(tegu_seek_bench PRIVATE tegu_app winmm psapi)
	target_include_directories(tegu_seek_bench PRIVATE bench tests)
	add_dependencies(tegu_seek_bench ffmpeg_plugin)

	# Export timings, and the digests of exports the export test compares with
	add_executable(tegu_export_bench bench/export_bench.cpp res/app.manifest)
	tegu_target_defaults(tegu_export_bench)
	target_link_libraries(tegu_export_bench PRIVATE tegu_app)
	target_include_directories(tegu_export_bench PRIVATE tests)
	add_dependencies(tegu_export_bench ffmpeg_plugin)

	# The resamplers' quality and CPU time beside swresample's, in a folder of its own with the FFmpeg
	# DLLs, so no other program finds them next to it
	add_executable(tegu_resampler_bench bench/resampler_bench.cpp res/app.manifest)
	tegu_target_defaults(tegu_resampler_bench)
	target_link_libraries(tegu_resampler_bench PRIVATE tegu_core tegu_ffmpeg)
	target_include_directories(tegu_resampler_bench PRIVATE tests)
	set_target_properties(tegu_resampler_bench PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/resampler_bench")

	# Draws the control bar into a PNG file from a hidden window
	add_executable(tegu_bar_snapshot bench/bar_snapshot.cpp res/app.manifest)
	tegu_target_defaults(tegu_bar_snapshot)
	target_link_libraries(tegu_bar_snapshot PRIVATE tegu_app)

	# Partitioned HRTF convolution CPU time for 7.1.4, 5.1, and 3rd-order Ambisonics
	add_executable(tegu_hrtf_bench bench/hrtf_bench.cpp res/app.manifest)
	tegu_target_defaults(tegu_hrtf_bench)
	target_link_libraries(tegu_hrtf_bench PRIVATE tegu_core tegu_pffft)

	# The CPU time of keeping the pitch at each speed
	add_executable(tegu_time_stretch_bench bench/time_stretch_bench.cpp res/app.manifest)
	tegu_target_defaults(tegu_time_stretch_bench)
	target_link_libraries(tegu_time_stretch_bench PRIVATE tegu_core)
	list(APPEND programs tegu_seek_bench tegu_export_bench tegu_resampler_bench tegu_bar_snapshot tegu_hrtf_bench tegu_time_stretch_bench)
endif()

# What a distribution holds: the player, its plugins and the licenses of what they use. The plugin
# SDK holds the same in its bin folder.
option(TEGU_SDK "Install the plugin SDK, with the player in its bin folder" OFF)
set(tegu_player_dir .)
if(TEGU_SDK)
	set(tegu_player_dir bin)
endif()
install(TARGETS tegumediaplayer RUNTIME DESTINATION ${tegu_player_dir})
install(FILES LICENSE DESTINATION ${tegu_player_dir}/licenses RENAME tegumediaplayer.txt)
install(FILES "${nlohmann_json_SOURCE_DIR}/LICENSE.MIT" DESTINATION ${tegu_player_dir}/licenses RENAME nlohmann-json.txt)
install(FILES "${pugixml_SOURCE_DIR}/LICENSE.md" DESTINATION ${tegu_player_dir}/licenses RENAME pugixml.txt)
install(FILES "${libmysofa_SOURCE_DIR}/LICENSE" DESTINATION ${tegu_player_dir}/licenses RENAME libmysofa.txt)
install(FILES "${pffft_SOURCE_DIR}/LICENSE.txt" DESTINATION ${tegu_player_dir}/licenses RENAME pffft.txt)
install(FILES "${zlib_SOURCE_DIR}/LICENSE" DESTINATION ${tegu_player_dir}/licenses RENAME zlib.txt)
install(FILES res/licenses/th-koeln-ku100.txt res/licenses/kdtree.txt DESTINATION ${tegu_player_dir}/licenses)

# Installs after building only the player and the plugins that come with it. The install target
# builds everything first, and in the presets with link-time code generation that relinks each test
# whenever the core changes.
add_custom_target(install_player
	COMMAND "${CMAKE_COMMAND}" --install "${CMAKE_BINARY_DIR}"
	USES_TERMINAL
	VERBATIM)
add_dependencies(install_player tegumediaplayer)
if(TEGU_SDK)
	# The SDK's own files are a component of their own, so they can be packed without the player
	install(DIRECTORY include/tegu DESTINATION include COMPONENT sdk)
	# The package has the player's version, so a plugin can ask find_package for the version it needs
	include(CMakePackageConfigHelpers)
	write_basic_package_version_file("${generated_dir}/tegu-config-version.cmake" VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
	install(FILES cmake/tegu-config.cmake "${generated_dir}/tegu-config-version.cmake" DESTINATION cmake COMPONENT sdk)
	install(FILES sdk/README.md LICENSE DESTINATION . COMPONENT sdk)
	install(DIRECTORY sdk/template DESTINATION . COMPONENT sdk)

	# The same files in zips in the build folder named with the version, which unpack into folders of
	# their names: tegumediaplayer-sdk-1.2.3.zip with everything, and
	# tegumediaplayer-sdk-1.2.3-without-player.zip without the bin folder
	set(CPACK_GENERATOR ZIP)
	set(CPACK_PACKAGE_FILE_NAME tegumediaplayer-sdk-${tegu_version_full})
	include(CPack)

	# One after the other, since CPack runs share a working folder
	if(tegu_stage STREQUAL "dev")
		add_custom_target(sdk_zips COMMAND "${CMAKE_COMMAND}" -E echo "No zips for a -dev version, so none reaches a release. Set version.txt to the release's version first.")
	else()
		add_custom_target(sdk_zips
			COMMAND "${CMAKE_CPACK_COMMAND}" --config CPackConfig.cmake
			COMMAND "${CMAKE_CPACK_COMMAND}" --config CPackConfig.cmake -D CPACK_ARCHIVE_COMPONENT_INSTALL=ON -D CPACK_COMPONENTS_ALL=sdk -D CPACK_COMPONENT_INCLUDE_TOPLEVEL_DIRECTORY=ON
				-D CPACK_PACKAGE_FILE_NAME=tegumediaplayer-sdk-${tegu_version_full}-without-player
				-D CPACK_ARCHIVE_SDK_FILE_NAME=tegumediaplayer-sdk-${tegu_version_full}-without-player
			WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
			VERBATIM)
		add_dependencies(sdk_zips tegumediaplayer organya_plugin)
	endif()
else()
	# The distribution in a zip in the build folder, tegumediaplayer-1.2.3.zip, which unpacks into a
	# folder of that name. The player depends on the plugins that come with it.
	set(CPACK_GENERATOR ZIP)
	set(CPACK_PACKAGE_FILE_NAME tegumediaplayer-${tegu_version_full})
	include(CPack)
	if(tegu_stage STREQUAL "dev")
		add_custom_target(dist_zip COMMAND "${CMAKE_COMMAND}" -E echo "No zip for a -dev version, so none reaches a release. Set version.txt to the release's version first.")
	else()
		add_custom_target(dist_zip
			COMMAND "${CMAKE_CPACK_COMMAND}" --config CPackConfig.cmake
			WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
			VERBATIM)
		add_dependencies(dist_zip tegumediaplayer)
	endif()
endif()

# The SDK's CMake package, which the bundled plugins and the tests' plugins build through
include(cmake/tegu-config.cmake)

if(TEGU_TESTS)
	include(tests/tests.cmake)
endif()

# Sanitized programs get the AddressSanitizer runtime next to them, and the ones given FFMPEG the
# FFmpeg DLLs
if(TEGU_SANITIZE)
	get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
	find_file(TEGU_ASAN_RUNTIME clang_rt.asan_dynamic-x86_64.dll HINTS "${compiler_dir}" NO_DEFAULT_PATH REQUIRED)
endif()
# One copy of each set for each folder that holds programs, which the programs there depend on. A copy
# after each program's link would race with the other programs in the folder, which link at the same
# time.
function(tegu_copy_runtime_dlls target)
	cmake_parse_arguments(PARSE_ARGV 1 arg "FFMPEG" "" "")
	get_target_property(dir ${target} RUNTIME_OUTPUT_DIRECTORY)
	if(NOT dir)
		get_target_property(dir ${target} BINARY_DIR)
	endif()
	set(kinds "")
	if(TEGU_SANITIZE)
		list(APPEND kinds asan)
	endif()
	if(arg_FFMPEG)
		list(APPEND kinds ffmpeg)
	endif()
	string(MD5 dir_hash "${dir}")
	foreach(kind IN LISTS kinds)
		set(copy_target "runtime_dlls_${kind}_${dir_hash}")
		if(TARGET ${copy_target})
			add_dependencies(${target} ${copy_target})
			continue()
		endif()
		if(kind STREQUAL "asan")
			set(dlls "${TEGU_ASAN_RUNTIME}")
		else()
			set(dlls ${ffmpeg_dll_paths})
		endif()
		set(copies "")
		foreach(dll IN LISTS dlls)
			get_filename_component(name "${dll}" NAME)
			list(APPEND copies "${dir}/${name}")
		endforeach()
		add_custom_command(OUTPUT ${copies}
			COMMAND ${CMAKE_COMMAND} -E copy ${dlls} "${dir}"
			DEPENDS ${dlls}
			VERBATIM)
		add_custom_target(${copy_target} DEPENDS ${copies})
		add_dependencies(${target} ${copy_target})
	endforeach()
endfunction()
foreach(target IN LISTS programs)
	tegu_copy_runtime_dlls(${target})
endforeach()
if(TEGU_TESTS)
	tegu_copy_runtime_dlls(tegu_resampler_bench FFMPEG)
endif()

# The plugins that come with the player, and their tests
add_subdirectory(plugins)
