# FFmpeg: the audio and video formats FFmpeg reads, through the FFmpeg DLLs the player ships. While
# the player still has its own FFmpeg player, the plugin builds into a folder of its own, so the
# player doesn't offer both for every file.

# The extensions of the audio and video types the player registers, for the open dialog
set(ffmpeg_extensions "")
foreach(kind IN ITEMS audio video)
	string(JSON count LENGTH "${media_types_json}" ${kind})
	math(EXPR last "${count} - 1")
	foreach(i RANGE ${last})
		string(JSON extension GET "${media_types_json}" ${kind} ${i})
		list(APPEND ffmpeg_extensions "${extension}")
	endforeach()
endforeach()
list(JOIN ffmpeg_extensions "|" ffmpeg_extensions)
set(ffmpeg_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(CONFIGURE OUTPUT "${ffmpeg_generated_dir}/ffmpeg_extensions.hpp" CONTENT "#pragma once\n\n#define TEGU_FFMPEG_EXTENSIONS \"${ffmpeg_extensions}\"\n")

tegu_add_plugin(ffmpeg_plugin ffmpeg_plugin.cpp codec.cpp describe.cpp media_file.cpp packet_decoder.cpp video_output.cpp)
tegu_target_defaults(ffmpeg_plugin)
target_include_directories(ffmpeg_plugin PRIVATE "${plugins_source_dir}" "${ffmpeg_generated_dir}")
target_include_directories(ffmpeg_plugin SYSTEM PRIVATE "${TEGU_FFMPEG_DIR}/include")
target_link_libraries(ffmpeg_plugin PRIVATE tegu_plugin_util ${ffmpeg_import_libs} d3d11)
add_dependencies(ffmpeg_plugin ffmpeg_import_libs)
set_target_properties(ffmpeg_plugin PROPERTIES OUTPUT_NAME ffmpeg RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/ffmpeg_plugin")
