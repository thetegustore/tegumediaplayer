# FFmpeg: the audio and video formats FFmpeg reads, through the FFmpeg DLLs the player ships

# The extensions of the audio and video types tools/register_file_types.ps1 registers, for the open
# dialog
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

tegu_bundled_plugin(ffmpeg
	SOURCES ffmpeg_plugin.cpp audio_converter.cpp codec.cpp describe.cpp loop_points.cpp loop_start_reader.cpp media_file.cpp packet_decoder.cpp video_output.cpp
	LIBRARIES tegu_plugin_util ${ffmpeg_import_libs} d3d11)
target_include_directories(ffmpeg_plugin PRIVATE "${plugins_source_dir}" "${ffmpeg_generated_dir}")
target_include_directories(ffmpeg_plugin SYSTEM PRIVATE "${TEGU_FFMPEG_DIR}/include")
add_dependencies(ffmpeg_plugin ffmpeg_import_libs)
