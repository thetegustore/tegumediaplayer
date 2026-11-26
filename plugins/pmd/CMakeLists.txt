# PMD: Peter Stuer's port of PMDWin and Aaron Giles's ymfm, built as their authors wrote them
file(GLOB pmd_engine_sources CONFIGURE_DEPENDS engine/*.cpp engine/ymfm/*.cpp)
add_library(tegu_pmd_engine STATIC ${pmd_engine_sources})
target_include_directories(tegu_pmd_engine SYSTEM PUBLIC engine engine/ymfm)
target_compile_definitions(tegu_pmd_engine PUBLIC UNICODE _UNICODE NOMINMAX)

# Streaming songs through the engine, for the plugin and its tests
add_library(tegu_pmd STATIC stream.cpp)
tegu_target_defaults(tegu_pmd)
target_include_directories(tegu_pmd PUBLIC "${plugins_source_dir}")
target_link_libraries(tegu_pmd PUBLIC tegu_pmd_engine tegu_plugin_util)

tegu_bundled_plugin(pmd SOURCES pmd_plugin.cpp LIBRARIES tegu_pmd)
install(FILES engine/LICENSE DESTINATION ${tegu_player_dir}/licenses RENAME pmd-engine.txt)
install(FILES engine/ymfm/LICENSE DESTINATION ${tegu_player_dir}/licenses RENAME ymfm.txt)

tegu_plugin_part_test(pmd_stream tegu_pmd)
tegu_plugin_test(pmd)
