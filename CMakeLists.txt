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

project(tegumediaplayer VERSION ${tegu_version} LANGUAGES CXX RC)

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

# The about window shows the libraries' license texts from where each library keeps its own
file(CONFIGURE OUTPUT "${generated_dir}/licenses.rc" CONTENT "#include \"resource.h\"

IDR_LICENSE_FFMPEG RCDATA \"${TEGU_FFMPEG_DIR}/LICENSE.txt\"
IDR_LICENSE_NLOHMANN_JSON RCDATA \"${nlohmann_json_SOURCE_DIR}/LICENSE.MIT\"
IDR_LICENSE_PUGIXML RCDATA \"${pugixml_SOURCE_DIR}/LICENSE.md\"
")

# The file types the player opens, from the list tools/register_file_types.ps1 registers too
set(media_types_file "${CMAKE_SOURCE_DIR}/res/media_types.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${media_types_file}")
file(READ "${media_types_file}" media_types_json)
set(media_type_arrays "")
foreach(kind IN ITEMS audio video playlist)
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
include(tools/string_table.cmake)
string(APPEND CMAKE_RC_FLAGS " /n")
set(strings_dir "${generated_dir}/strings")
tegu_string_table("${CMAKE_SOURCE_DIR}/res/strings/en" 1 "${strings_dir}/ui_strings.rc" "${strings_dir}/ui_strings.hpp")

# The package's .lib files are GNU-style import libraries, which the linker can't delay-load
# through. MSVC import libraries are made from its .def files instead.
set(ffmpeg_libs avformat avcodec avutil swresample swscale)
set(ffmpeg_dlls "")
set(ffmpeg_import_libs "")
foreach(lib IN LISTS ffmpeg_libs)
	file(GLOB def "${TEGU_FFMPEG_DIR}/lib/${lib}-*.def")
	list(LENGTH def def_count)
	if(NOT def_count EQUAL 1)
		message(FATAL_ERROR "Expected one ${lib}-*.def in ${TEGU_FFMPEG_DIR}/lib")
	endif()
	get_filename_component(dll_name "${def}" NAME_WE)
	set(import_lib "${generated_dir}/lib/${lib}.lib")
	add_custom_command(
		OUTPUT "${import_lib}"
		COMMAND "${CMAKE_AR}" /nologo /machine:x64 "/def:${def}" "/name:${dll_name}.dll" "/out:${import_lib}"
		DEPENDS "${def}"
		COMMENT "Making the import library for ${dll_name}.dll"
		VERBATIM)
	list(APPEND ffmpeg_dlls "${dll_name}.dll")
	list(APPEND ffmpeg_import_libs "${import_lib}")
endforeach()
add_custom_target(ffmpeg_import_libs DEPENDS ${ffmpeg_import_libs})
list(TRANSFORM ffmpeg_dlls PREPEND "${TEGU_FFMPEG_DIR}/bin/" OUTPUT_VARIABLE ffmpeg_dll_paths)
list(TRANSFORM ffmpeg_dlls PREPEND "\"" OUTPUT_VARIABLE quoted_dlls)
list(TRANSFORM quoted_dlls APPEND "\"")
list(JOIN quoted_dlls ", " quoted_dlls)
file(CONFIGURE OUTPUT "${generated_dir}/ffmpeg_dlls.hpp" CONTENT "#pragma once\n\nnamespace tegu {\n\ninline constexpr const char* ffmpeg_dlls[] = {${quoted_dlls}};\n\n}\n")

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
	src/audio/audio_devices.cpp
	src/audio/capture_output.cpp
	src/audio/peak_limiter.cpp
	src/audio/wasapi_output.cpp
	src/export/audio_export.cpp
	src/export/export_formats.cpp
	src/export/export_job.cpp
	src/export/ffmpeg_pcm_source.cpp
	src/export/formats/aac.cpp
	src/export/formats/aiff.cpp
	src/export/formats/alac.cpp
	src/export/formats/flac.cpp
	src/export/formats/mp3.cpp
	src/export/formats/opus.cpp
	src/export/formats/vorbis.cpp
	src/export/formats/wav.cpp
	src/export/formats/wavpack.cpp
	src/export/plugin_pcm_source.cpp
	src/player/clock.cpp
	src/player/ffmpeg_source/decoder.cpp
	src/player/ffmpeg_source/describe_media.cpp
	src/player/ffmpeg_source/ffmpeg_source.cpp
	src/player/ffmpeg_source/ffmpeg_source_decode.cpp
	src/player/ffmpeg_source/ffmpeg_source_read.cpp
	src/player/ffmpeg_source/packet_queue.cpp
	src/player/folder_cover.cpp
	src/player/frame_queue.cpp
	src/player/media_describer.cpp
	src/player/media_types.cpp
	src/player/player.cpp
	src/player/player_audio.cpp
	src/player/player_export.cpp
	src/player/player_present.cpp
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
	src/video/renderer.cpp
	src/video/renderer_convert.cpp
	src/video/renderer_output.cpp
	${shader_headers})
tegu_target_defaults(tegu_core)
target_include_directories(tegu_core PUBLIC src include "${strings_dir}" PRIVATE "${generated_dir}")

# Each program that links the core gets the string table
target_sources(tegu_core INTERFACE "${strings_dir}/ui_strings.rc")
target_include_directories(tegu_core SYSTEM PUBLIC "${TEGU_FFMPEG_DIR}/include")
target_link_libraries(tegu_core PUBLIC ${ffmpeg_import_libs} d3d11 dxgi avrt ole32 shlwapi windowscodecs)
add_dependencies(tegu_core ffmpeg_import_libs)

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
target_link_libraries(tegu_app PUBLIC tegu_core nlohmann_json::nlohmann_json pugixml::pugixml comctl32 dwmapi gdiplus shell32 shlwapi uxtheme winhttp)

# The resource compiler doesn't report the files a script pulls in, so a new icon wouldn't rebuild
# the programs without this
set_source_files_properties(res/app.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/app.ico")

# The player application
add_executable(tegumediaplayer WIN32
	src/main.cpp
	src/ffmpeg/preload.cpp
	res/app.manifest
	res/app.rc
	"${generated_dir}/licenses.rc")
tegu_target_defaults(tegumediaplayer)
target_include_directories(tegumediaplayer PRIVATE "${generated_dir}" res)
target_link_libraries(tegumediaplayer PRIVATE tegu_app delayimp)

# FFmpeg loads in the background after the window shows instead of before the process starts
list(TRANSFORM ffmpeg_dlls PREPEND "/DELAYLOAD:" OUTPUT_VARIABLE delayload_options)
target_link_options(tegumediaplayer PRIVATE ${delayload_options})

# Seek and open timings through the player's public interface
add_executable(tegu_seek_bench bench/seek_bench.cpp bench/memory_report.cpp bench/reference_audio.cpp res/app.manifest)
tegu_target_defaults(tegu_seek_bench)
target_link_libraries(tegu_seek_bench PRIVATE tegu_app winmm psapi)
target_include_directories(tegu_seek_bench PRIVATE bench)

# Draws the control bar into a PNG file from a hidden window
add_executable(tegu_bar_snapshot bench/bar_snapshot.cpp res/app.manifest)
tegu_target_defaults(tegu_bar_snapshot)
target_link_libraries(tegu_bar_snapshot PRIVATE tegu_app)

# What a distribution holds: the player, the FFmpeg DLLs and the licenses of what it uses. The plugin
# SDK holds the same in its bin folder.
option(TEGU_SDK "Install the plugin SDK, with the player in its bin folder" OFF)
set(tegu_player_dir .)
if(TEGU_SDK)
	set(tegu_player_dir bin)
endif()
install(TARGETS tegumediaplayer RUNTIME DESTINATION ${tegu_player_dir})
install(FILES ${ffmpeg_dll_paths} DESTINATION ${tegu_player_dir})
install(FILES LICENSE DESTINATION ${tegu_player_dir}/licenses RENAME tegumediaplayer.txt)
install(FILES "${TEGU_FFMPEG_DIR}/LICENSE.txt" DESTINATION ${tegu_player_dir}/licenses RENAME FFmpeg.txt)
install(FILES "${nlohmann_json_SOURCE_DIR}/LICENSE.MIT" DESTINATION ${tegu_player_dir}/licenses RENAME nlohmann-json.txt)
install(FILES "${pugixml_SOURCE_DIR}/LICENSE.md" DESTINATION ${tegu_player_dir}/licenses RENAME pugixml.txt)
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

# Tests run without showing any window
enable_testing()
set(programs tegumediaplayer tegu_seek_bench tegu_bar_snapshot)
foreach(subject IN ITEMS about_window app_state app_state_file audio_tap chroma_siting clock control_bar dark_menu_bar dark_mode display_color export_window file_handlers file_uri folder_cover folder_files group_list info_tabs json_file key_bindings m3u main_menu matrix3 media_info_window message number_text open_with_prompt options_window peak_limiter picture_bytes playlist playlist_file playlist_panel plugin_protocol plugin_settings png_file resource_text settings_file shared_texture text_compare time_text ui_string update_release volume_steps window_theme windows_check xspf)
	add_executable(${subject}_test tests/${subject}_test.cpp res/app.manifest)
	tegu_target_defaults(${subject}_test)
	target_include_directories(${subject}_test PRIVATE tests)
	target_link_libraries(${subject}_test PRIVATE tegu_app)
	add_test(NAME ${subject} COMMAND ${subject}_test)
	list(APPEND programs ${subject}_test)
endforeach()
# These read the icon or the license texts from the program's resources
foreach(target IN ITEMS about_window_test media_info_window_test resource_text_test)
	target_sources(${target} PRIVATE res/app.rc "${generated_dir}/licenses.rc")
	target_include_directories(${target} PRIVATE "${generated_dir}" res)
endforeach()
# Strings of its own, after the player's, for the characters and placeholders the player's lack
tegu_string_table("${CMAKE_SOURCE_DIR}/tests/strings" 60000 "${strings_dir}/test_strings.rc" "${strings_dir}/test_strings.hpp")
target_sources(ui_string_test PRIVATE "${strings_dir}/test_strings.rc")
add_executable(player_close_test tests/player_close_test.cpp res/app.manifest)
tegu_target_defaults(player_close_test)
target_include_directories(player_close_test PRIVATE tests)
target_link_libraries(player_close_test PRIVATE tegu_core winmm)
add_test(NAME player_close COMMAND player_close_test "${CMAKE_SOURCE_DIR}/tests/media/short.mkv")
list(APPEND programs player_close_test)
add_executable(player_end_test tests/player_end_test.cpp res/app.manifest)
tegu_target_defaults(player_end_test)
target_include_directories(player_end_test PRIVATE tests)
target_link_libraries(player_end_test PRIVATE tegu_core)
add_test(NAME player_end COMMAND player_end_test)
list(APPEND programs player_end_test)
foreach(subject IN ITEMS player_picture player_speed player_start player_statistics)
	add_executable(${subject}_test tests/${subject}_test.cpp res/app.manifest)
	tegu_target_defaults(${subject}_test)
	target_include_directories(${subject}_test PRIVATE tests)
	target_link_libraries(${subject}_test PRIVATE tegu_core)
	add_test(NAME ${subject} COMMAND ${subject}_test "${CMAKE_SOURCE_DIR}/tests/media/short.mkv")
	list(APPEND programs ${subject}_test)
endforeach()
# A plugin for the tests, alone in its folder so the tests can look for plugins there. It builds
# through the SDK's CMake package, as plugins outside this project do.
include(cmake/tegu-config.cmake)
tegu_add_plugin(tegu_test_plugin tests/plugins/test_plugin.cpp)
tegu_target_defaults(tegu_test_plugin)
target_link_libraries(tegu_test_plugin PRIVATE d3d11)
set_target_properties(tegu_test_plugin PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/test_plugins")
foreach(subject IN ITEMS plugin_catalog plugin_export plugin_player plugin_source_device)
	add_executable(${subject}_test tests/${subject}_test.cpp res/app.manifest)
	tegu_target_defaults(${subject}_test)
	target_include_directories(${subject}_test PRIVATE tests)
	target_link_libraries(${subject}_test PRIVATE tegu_core)
	add_dependencies(${subject}_test tegu_test_plugin)
	add_test(NAME ${subject} COMMAND ${subject}_test "$<TARGET_FILE_DIR:tegu_test_plugin>")
	list(APPEND programs ${subject}_test)
endforeach()
# A visualizer for the tests, in a folder of its own, so the tests of plugins that play files find
# only those
tegu_add_plugin(tegu_test_visualizer tests/plugins/test_visualizer.cpp)
tegu_target_defaults(tegu_test_visualizer)
target_link_libraries(tegu_test_visualizer PRIVATE d3d11)
set_target_properties(tegu_test_visualizer PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/test_visualizers")
add_executable(plugin_visualizer_test tests/plugin_visualizer_test.cpp res/app.manifest)
tegu_target_defaults(plugin_visualizer_test)
target_include_directories(plugin_visualizer_test PRIVATE tests)
target_link_libraries(plugin_visualizer_test PRIVATE tegu_core)
add_dependencies(plugin_visualizer_test tegu_test_plugin tegu_test_visualizer)
add_test(NAME plugin_visualizer COMMAND plugin_visualizer_test "$<TARGET_FILE_DIR:tegu_test_plugin>" "$<TARGET_FILE_DIR:tegu_test_visualizer>")
list(APPEND programs plugin_visualizer_test)
add_executable(media_info_test tests/media_info_test.cpp res/app.manifest)
tegu_target_defaults(media_info_test)
target_include_directories(media_info_test PRIVATE tests)
target_link_libraries(media_info_test PRIVATE tegu_core)
add_test(NAME media_info COMMAND media_info_test "${CMAKE_SOURCE_DIR}/tests/media/short.mkv" "${CMAKE_SOURCE_DIR}/tests/media/tagged.m4a" "${CMAKE_SOURCE_DIR}/tests/media/tagged.opus")
list(APPEND programs media_info_test)
add_executable(audio_export_test tests/audio_export_test.cpp res/app.manifest)
tegu_target_defaults(audio_export_test)
target_include_directories(audio_export_test PRIVATE tests)
target_link_libraries(audio_export_test PRIVATE tegu_core)
add_test(NAME audio_export COMMAND audio_export_test "${CMAKE_SOURCE_DIR}/tests/media")
list(APPEND programs audio_export_test)
add_executable(media_describer_test tests/media_describer_test.cpp res/app.manifest)
tegu_target_defaults(media_describer_test)
target_include_directories(media_describer_test PRIVATE tests)
target_link_libraries(media_describer_test PRIVATE tegu_core)
add_dependencies(media_describer_test tegu_test_plugin)
add_test(NAME media_describer COMMAND media_describer_test "$<TARGET_FILE_DIR:tegu_test_plugin>" "${CMAKE_SOURCE_DIR}/tests/media")
list(APPEND programs media_describer_test)

# The SDK's template plugin, built as a plugin author builds it and then played
set(sdk_template_build "${CMAKE_BINARY_DIR}/sdk_template")
add_test(NAME sdk_template_build COMMAND ${CMAKE_COMMAND}
	"-DSOURCE=${CMAKE_SOURCE_DIR}/sdk/template" "-DBUILD=${sdk_template_build}" "-DSDK=${CMAKE_SOURCE_DIR}/cmake" "-DCOMPILER=${CMAKE_CXX_COMPILER}"
	-P "${CMAKE_SOURCE_DIR}/tests/support/build_sdk_template.cmake")
set_tests_properties(sdk_template_build PROPERTIES FIXTURES_SETUP sdk_template)
add_executable(sdk_template_test tests/sdk_template_test.cpp res/app.manifest)
tegu_target_defaults(sdk_template_test)
target_include_directories(sdk_template_test PRIVATE tests)
target_link_libraries(sdk_template_test PRIVATE tegu_core)
add_test(NAME sdk_template COMMAND sdk_template_test "${sdk_template_build}")
set_tests_properties(sdk_template PROPERTIES FIXTURES_REQUIRED sdk_template)
list(APPEND programs sdk_template_test)

# Every program gets the FFmpeg DLLs next to it, and sanitized ones the AddressSanitizer runtime
if(TEGU_SANITIZE)
	get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
	find_file(TEGU_ASAN_RUNTIME clang_rt.asan_dynamic-x86_64.dll HINTS "${compiler_dir}" NO_DEFAULT_PATH REQUIRED)
endif()
function(tegu_copy_runtime_dlls target)
	add_custom_command(TARGET ${target} POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ffmpeg_dll_paths} "$<TARGET_FILE_DIR:${target}>"
		VERBATIM)
	if(TEGU_SANITIZE)
		add_custom_command(TARGET ${target} POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E copy_if_different "${TEGU_ASAN_RUNTIME}" "$<TARGET_FILE_DIR:${target}>"
			VERBATIM)
	endif()
endfunction()
foreach(target IN LISTS programs)
	tegu_copy_runtime_dlls(${target})
endforeach()

# The plugins that come with the player, and their tests
add_subdirectory(plugins)
