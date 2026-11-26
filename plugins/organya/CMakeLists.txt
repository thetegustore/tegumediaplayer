# Organya: reading songs and soundbanks and playing them, for the plugin and its tests
set(default_soundbank_source "${generated_dir}/organya/default_soundbank.cpp")
add_custom_command(
	OUTPUT "${default_soundbank_source}"
	COMMAND ${CMAKE_COMMAND} "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/default.wdb" "-DOUTPUT=${default_soundbank_source}"
		-DNAME=tegu_organya_default_soundbank -P "${CMAKE_SOURCE_DIR}/tools/embed_file.cmake"
	DEPENDS default.wdb "${CMAKE_SOURCE_DIR}/tools/embed_file.cmake"
	COMMENT "Building the default soundbank into the Organya plugin"
	VERBATIM)
add_library(tegu_organya STATIC
	player.cpp
	song.cpp
	soundbank.cpp
	stream.cpp
	"${default_soundbank_source}")
tegu_target_defaults(tegu_organya)
target_include_directories(tegu_organya PUBLIC "${plugins_source_dir}")
target_link_libraries(tegu_organya PUBLIC tegu_dsound tegu_plugin_util)

tegu_bundled_plugin(organya SOURCES organya_plugin.cpp LIBRARIES tegu_organya)

foreach(subject IN ITEMS organya_player organya_song organya_soundbank organya_stream)
	tegu_plugin_part_test(${subject} tegu_organya)
endforeach()
tegu_plugin_test(organya)
