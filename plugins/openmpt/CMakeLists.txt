# OpenMPT: libopenmpt, which plays tracker modules, built from its source release, which has no CMake
# build of its own

# The C files of libopenmpt's bundled decoders need the C compiler
enable_language(C)

FetchContent_Declare(libopenmpt
	URL https://lib.openmpt.org/files/libopenmpt/src/libopenmpt-0.8.10+release.makefile.tar.gz
	URL_HASH SHA256=95073a10d33d0ed4352f41b68edccb9636002d2626f9fd2e00b191fcaabdd876
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
	SYSTEM)
FetchContent_MakeAvailable(libopenmpt)

# The sources its own makefile builds the library from
set(libopenmpt_source_folders
	src/openmpt/all
	src/openmpt/base
	src/openmpt/fileformat_base
	src/openmpt/logging
	src/openmpt/random
	src/openmpt/soundbase
	src/openmpt/soundfile_data
	common
	soundlib
	soundlib/plugins
	soundlib/plugins/dmo
	sounddsp
	libopenmpt)
set(libopenmpt_sources "")
foreach(folder IN LISTS libopenmpt_source_folders)
	file(GLOB folder_sources CONFIGURE_DEPENDS "${libopenmpt_SOURCE_DIR}/${folder}/*.cpp")
	list(APPEND libopenmpt_sources ${folder_sources})
endforeach()

# Its bundled decoders for the compressed samples of some formats
set(libopenmpt_decoders
	"${libopenmpt_SOURCE_DIR}/include/miniz/miniz.c"
	"${libopenmpt_SOURCE_DIR}/include/minimp3/minimp3.c"
	"${libopenmpt_SOURCE_DIR}/include/stb_vorbis/stb_vorbis.c")

add_library(tegu_libopenmpt STATIC ${libopenmpt_sources} ${libopenmpt_decoders})
target_include_directories(tegu_libopenmpt PRIVATE
	"${libopenmpt_SOURCE_DIR}/src"
	"${libopenmpt_SOURCE_DIR}/common"
	"${libopenmpt_SOURCE_DIR}/include")
target_include_directories(tegu_libopenmpt SYSTEM PUBLIC "${libopenmpt_SOURCE_DIR}")

# MPT_WITH_DMO lets modules use the DirectX Media Object effects of Windows
target_compile_definitions(tegu_libopenmpt PRIVATE
	LIBOPENMPT_BUILD
	MPT_WITH_DMO
	MPT_WITH_MINIZ
	MPT_WITH_MINIMP3
	MPT_WITH_STBVORBIS
	STB_VORBIS_NO_PULLDATA_API
	STB_VORBIS_NO_STDIO
	NOMINMAX
	UNICODE
	_UNICODE
	_CRT_SECURE_NO_WARNINGS)
target_compile_options(tegu_libopenmpt PRIVATE /w /utf-8 $<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus /Zc:preprocessor>)
target_link_libraries(tegu_libopenmpt PUBLIC ole32 oleaut32 rpcrt4 strmiids dmoguids)

# Playing songs through the library, for the plugin and its tests
add_library(tegu_openmpt STATIC stream.cpp)
tegu_target_defaults(tegu_openmpt)
target_include_directories(tegu_openmpt PUBLIC "${plugins_source_dir}")
target_link_libraries(tegu_openmpt PUBLIC tegu_libopenmpt tegu_plugin_util)

tegu_bundled_plugin(openmpt SOURCES openmpt_plugin.cpp LIBRARIES tegu_openmpt)
install(FILES "${libopenmpt_SOURCE_DIR}/LICENSE" DESTINATION ${tegu_player_dir}/licenses RENAME libopenmpt.txt)
install(FILES "${libopenmpt_SOURCE_DIR}/include/miniz/LICENSE" DESTINATION ${tegu_player_dir}/licenses RENAME miniz.txt)

tegu_plugin_part_test(openmpt_stream tegu_openmpt)
tegu_plugin_test(openmpt)
