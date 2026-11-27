# The plugins that come with the player, each in a folder of its own. Each builds into the plugins
# folder next to the player.

set(plugins_output_dir "${CMAKE_BINARY_DIR}/plugins")

# The plugins' code includes its files by their folder, such as "organya/song.hpp"
set(plugins_source_dir "${CMAKE_CURRENT_SOURCE_DIR}")

# The player's helpers for reading files and converting text, which plugins build in
add_library(tegu_plugin_util STATIC
	"${CMAKE_SOURCE_DIR}/src/util/file_bytes.cpp"
	"${CMAKE_SOURCE_DIR}/src/util/number_format.cpp"
	"${CMAKE_SOURCE_DIR}/src/util/picture_bytes.cpp"
	"${CMAKE_SOURCE_DIR}/src/util/text_compare.cpp"
	"${CMAKE_SOURCE_DIR}/src/util/time_text.cpp"
	"${CMAKE_SOURCE_DIR}/src/util/utf8.cpp")
tegu_target_defaults(tegu_plugin_util)
target_include_directories(tegu_plugin_util PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(tegu_plugin_util PUBLIC ole32 windowscodecs)

# A plugin DLL with the name, built through the SDK's CMake package from the sources and linked with
# the libraries, which goes into the plugins folder of the build and of the distribution. The player
# runs it from its build folder too. With FOLDER, the DLL goes in a folder of the plugin's name in
# the plugins folder, where DLLs it depends on can go beside it.
function(tegu_bundled_plugin name)
	cmake_parse_arguments(PARSE_ARGV 1 arg "FOLDER" "" "SOURCES;LIBRARIES")
	tegu_add_plugin(${name}_plugin ${arg_SOURCES})
	tegu_target_defaults(${name}_plugin)
	target_link_libraries(${name}_plugin PRIVATE ${arg_LIBRARIES})
	set(folder "")
	if(arg_FOLDER)
		set(folder "/${name}")
	endif()
	set_target_properties(${name}_plugin PROPERTIES OUTPUT_NAME ${name} RUNTIME_OUTPUT_DIRECTORY "${plugins_output_dir}${folder}")
	install(TARGETS ${name}_plugin RUNTIME DESTINATION ${tegu_player_dir}/plugins${folder})
	add_dependencies(tegumediaplayer ${name}_plugin)
endfunction()

# A test of a plugin's part, tests/<subject>_test.cpp, linked with the library
function(tegu_plugin_part_test subject library)
	if(NOT TEGU_TESTS)
		return()
	endif()
	add_executable(${subject}_test "${CMAKE_SOURCE_DIR}/tests/${subject}_test.cpp" "${CMAKE_SOURCE_DIR}/res/app.manifest")
	tegu_target_defaults(${subject}_test)
	target_include_directories(${subject}_test PRIVATE "${CMAKE_SOURCE_DIR}/tests")
	target_link_libraries(${subject}_test PRIVATE ${library})
	add_test(NAME ${subject} COMMAND ${subject}_test)
	tegu_copy_runtime_dlls(${subject}_test)
endfunction()

# The plugin as the player runs it, tests/<name>_plugin_test.cpp
function(tegu_plugin_test name)
	if(NOT TEGU_TESTS)
		return()
	endif()
	add_executable(${name}_plugin_test "${CMAKE_SOURCE_DIR}/tests/${name}_plugin_test.cpp" "${CMAKE_SOURCE_DIR}/res/app.manifest")
	tegu_target_defaults(${name}_plugin_test)
	target_include_directories(${name}_plugin_test PRIVATE "${CMAKE_SOURCE_DIR}/tests")
	target_link_libraries(${name}_plugin_test PRIVATE tegu_core)
	add_dependencies(${name}_plugin_test ${name}_plugin)
	add_test(NAME ${name}_plugin COMMAND ${name}_plugin_test "${plugins_output_dir}")
	tegu_copy_runtime_dlls(${name}_plugin_test)
endfunction()

add_subdirectory(dsound)
add_subdirectory(organya)
add_subdirectory(midi)
add_subdirectory(pmd)
add_subdirectory(openmpt)
add_subdirectory(vgm)
add_subdirectory(milkdrop3)
add_subdirectory(ffmpeg)
