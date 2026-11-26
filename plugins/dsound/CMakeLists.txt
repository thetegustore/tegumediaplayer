# A mixer that mixes sounds as DirectSound does, for plugins that play what played through it
add_library(tegu_dsound STATIC dsound_mixer.cpp)
tegu_target_defaults(tegu_dsound)
target_include_directories(tegu_dsound PUBLIC "${plugins_source_dir}")
# Its results match DirectSound's only with float arithmetic as written: without fused multiply-add
# contraction, which MSVC's /fp:precise does only with /fp:contract, and without reassociation
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
	target_compile_options(tegu_dsound PRIVATE /fp:precise /clang:-ffp-contract=off)
else()
	target_compile_options(tegu_dsound PRIVATE /fp:precise)
endif()

tegu_plugin_part_test(dsound_mixer tegu_dsound)
