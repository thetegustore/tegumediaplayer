# The CMake package of the Tegu Media Player plugin SDK. It gives the plugin interface as the target
# tegu::plugin, and tegu_add_plugin to build a plugin DLL with it.

include_guard(GLOBAL)
get_filename_component(tegu_sdk_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

if(NOT TARGET tegu::plugin)
	add_library(tegu::plugin INTERFACE IMPORTED)
	set_target_properties(tegu::plugin PROPERTIES
		INTERFACE_INCLUDE_DIRECTORIES "${tegu_sdk_root}/include"
		INTERFACE_COMPILE_FEATURES cxx_std_20
		INTERFACE_COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
endif()

# Where each build copies its plugin, so the player in the SDK finds it when it starts
set(TEGU_PLUGINS_DIR "${tegu_sdk_root}/bin/plugins" CACHE PATH "Folder each build copies its plugin into")

# Builds a plugin DLL from the sources, and copies it into TEGU_PLUGINS_DIR after each build when the
# player is next to that folder
function(tegu_add_plugin target)
	add_library(${target} SHARED ${ARGN})
	target_link_libraries(${target} PRIVATE tegu::plugin)
	get_filename_component(player_dir "${TEGU_PLUGINS_DIR}" DIRECTORY)
	if(EXISTS "${player_dir}/tegumediaplayer.exe")
		add_custom_command(TARGET ${target} POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E make_directory "${TEGU_PLUGINS_DIR}"
			COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${target}>" "${TEGU_PLUGINS_DIR}"
			VERBATIM)
	endif()
endfunction()
