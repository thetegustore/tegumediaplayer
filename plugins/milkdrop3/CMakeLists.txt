# MilkDrop3: the visualizer of MilkDrop3's public source, which draws with Direct3D 11 through dx9on11
# and runs the presets' expressions with projectm-eval

# projectm-eval, from its release archive, with the ns-eel2 interface MilkDrop's code calls
FetchContent_Declare(projectm_eval
	URL https://github.com/projectM-visualizer/projectm-eval/archive/refs/tags/v1.0.8.tar.gz
	URL_HASH SHA256=f47e0a8b12f19c5399e47b03f50e03d9b7ae43d7b390166a786000016f407a3b
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
	SYSTEM)
set(BUILD_NS_EEL_SHIM ON)
set(ENABLE_PROJECTM_EVAL_INSTALL OFF)

# The archive's generated parser stays as it is, even where Bison and Flex are installed
set(CMAKE_DISABLE_FIND_PACKAGE_BISON TRUE)
set(CMAKE_DISABLE_FIND_PACKAGE_FLEX TRUE)
FetchContent_MakeAvailable(projectm_eval)

# Direct3D 9 calls on Direct3D 11, with the fixed-function pipeline's shaders compiled by fxc
set(milkdrop3_generated_dir "${generated_dir}/milkdrop3")
set(milkdrop3_shader_headers "")
foreach(entry IN ITEMS vs_color:vs_4_0 vs_textured:vs_4_0 ps_color:ps_4_0 ps_textured:ps_4_0)
	string(REPLACE ":" ";" entry "${entry}")
	list(GET entry 0 name)
	list(GET entry 1 profile)
	set(header "${milkdrop3_generated_dir}/shaders/${name}.h")
	add_custom_command(
		OUTPUT "${header}"
		COMMAND "${FXC}" /nologo /O3 /T ${profile} /E ${name} /Vn g_${name} /Fh "${header}" "${CMAKE_CURRENT_SOURCE_DIR}/dx9on11/fixed_function.hlsl"
		DEPENDS dx9on11/fixed_function.hlsl
		COMMENT "Compiling shader ${name}"
		VERBATIM)
	list(APPEND milkdrop3_shader_headers "${header}")
endforeach()
add_library(tegu_dx9on11 STATIC
	dx9on11/constant_table.cpp
	dx9on11/device.cpp
	dx9on11/shader.cpp
	dx9on11/texture.cpp
	${milkdrop3_shader_headers})
tegu_target_defaults(tegu_dx9on11)
target_include_directories(tegu_dx9on11 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" PRIVATE "${generated_dir}")
target_link_libraries(tegu_dx9on11 PUBLIC d3d11 d3dcompiler)

# MilkDrop's shader files, built into the plugin
set(milkdrop3_data_sources "")
foreach(file IN ITEMS include warp_vs warp_ps comp_vs comp_ps blur_vs blur1_ps blur2_ps)
	set(source "${milkdrop3_generated_dir}/data/${file}_fx.cpp")
	add_custom_command(
		OUTPUT "${source}"
		COMMAND ${CMAKE_COMMAND} "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/engine/data/${file}.fx" "-DOUTPUT=${source}"
			-DNAME=milkdrop3_${file}_fx -P "${CMAKE_SOURCE_DIR}/tools/embed_file.cmake"
		DEPENDS engine/data/${file}.fx "${CMAKE_SOURCE_DIR}/tools/embed_file.cmake"
		COMMENT "Building ${file}.fx into the MilkDrop3 plugin"
		VERBATIM)
	list(APPEND milkdrop3_data_sources "${source}")
endforeach()

# MilkDrop3's engine, which keeps MilkDrop's code style and its own warnings
file(GLOB milkdrop3_engine_sources CONFIGURE_DEPENDS engine/*.cpp)
add_library(tegu_milkdrop3_engine STATIC ${milkdrop3_engine_sources} data_files.cpp ${milkdrop3_data_sources})
target_include_directories(tegu_milkdrop3_engine PUBLIC engine "${projectm_eval_SOURCE_DIR}/ns-eel2-shim" PRIVATE "${plugins_source_dir}")
target_compile_definitions(tegu_milkdrop3_engine PRIVATE _CRT_SECURE_NO_WARNINGS)
target_compile_options(tegu_milkdrop3_engine PRIVATE /W3 /utf-8 /wd4244 /wd4267 /wd4305 /wd4018 /wd4996)
target_link_libraries(tegu_milkdrop3_engine PUBLIC tegu_dx9on11 projectM_ns-eel2 tegu_plugin_util)

tegu_bundled_plugin(milkdrop3 SOURCES milkdrop3_plugin.cpp LIBRARIES tegu_milkdrop3_engine)
target_include_directories(milkdrop3_plugin PRIVATE "${plugins_source_dir}")
install(FILES engine/LICENSE.txt DESTINATION ${tegu_player_dir}/licenses RENAME MilkDrop3.txt)
install(FILES engine/LICENSE-milkdrop2.txt DESTINATION ${tegu_player_dir}/licenses RENAME MilkDrop2.txt)
install(FILES "${projectm_eval_SOURCE_DIR}/LICENSE.md" DESTINATION ${tegu_player_dir}/licenses RENAME projectm-eval.txt)

# The presets and textures of MilkDrop3's release, which tools/fetch_milkdrop3.ps1 puts in
# third_party/milkdrop3, go into a folder next to the plugin
set(TEGU_MILKDROP3_DIR "${CMAKE_SOURCE_DIR}/third_party/milkdrop3" CACHE PATH "MilkDrop3's presets and textures")
if(EXISTS "${TEGU_MILKDROP3_DIR}/presets")
	add_custom_command(TARGET milkdrop3_plugin POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_directory "${TEGU_MILKDROP3_DIR}" "${plugins_output_dir}/milkdrop3"
		VERBATIM)
	install(DIRECTORY "${TEGU_MILKDROP3_DIR}/" DESTINATION ${tegu_player_dir}/plugins/milkdrop3)
else()
	message(STATUS "MilkDrop3's presets aren't in ${TEGU_MILKDROP3_DIR}, so the plugin comes without them. Run tools/fetch_milkdrop3.ps1 to get them.")
endif()

if(TEGU_TESTS)
	# The plugin drawing frames on a device of its own, in this process and without a window
	add_executable(milkdrop3_plugin_test "${CMAKE_SOURCE_DIR}/tests/milkdrop3_plugin_test.cpp" "${CMAKE_SOURCE_DIR}/res/app.manifest")
	tegu_target_defaults(milkdrop3_plugin_test)
	target_include_directories(milkdrop3_plugin_test PRIVATE "${CMAKE_SOURCE_DIR}/tests")
	target_link_libraries(milkdrop3_plugin_test PRIVATE tegu_core)
	tegu_copy_runtime_dlls(milkdrop3_plugin_test)
	add_dependencies(milkdrop3_plugin_test milkdrop3_plugin)
	add_test(NAME milkdrop3_plugin COMMAND milkdrop3_plugin_test "$<TARGET_FILE:milkdrop3_plugin>" "${TEGU_MILKDROP3_DIR}")

	# Every preset of the folder loading and drawing in the engine
	add_executable(milkdrop3_presets_test "${CMAKE_SOURCE_DIR}/tests/milkdrop3_presets_test.cpp" "${CMAKE_SOURCE_DIR}/res/app.manifest")
	tegu_target_defaults(milkdrop3_presets_test)
	target_include_directories(milkdrop3_presets_test PRIVATE "${CMAKE_SOURCE_DIR}/tests")
	target_link_libraries(milkdrop3_presets_test PRIVATE tegu_milkdrop3_engine)
	add_test(NAME milkdrop3_presets COMMAND milkdrop3_presets_test "${TEGU_MILKDROP3_DIR}")
endif()
