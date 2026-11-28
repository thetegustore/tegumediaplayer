# VGM: libvgm, which plays the logs of video game sound chips, built from the source of its latest
# commit, which has no release. Its player uses the top-level zlib for compressed files.

# The libraries are added one by one below, because the project's top-level CMake file exports them
# in a way that fails with a zlib built from source. That file isn't a CMake project of the folder
# it names, so MakeAvailable only downloads.
FetchContent_Declare(libvgm
	URL https://github.com/ValleyBell/libvgm/archive/c5c03a2c2514d38d2ab7b7e8dbd021af0b8292cb.tar.gz
	URL_HASH SHA256=7d42261b96df9cf449c7a346175610572f4574063e5ef5e771302a6bd8e3d37d
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
	SYSTEM
	SOURCE_SUBDIR libs)
FetchContent_MakeAvailable(libvgm)

# What the libraries' folders take from that top-level file
include(GNUInstallDirs)
include("${libvgm_SOURCE_DIR}/cmake/utils.cmake")
set(LIBVGM_NAME libvgm)
set(LIBVGM_VERSION 0.1)
set(LIBVGM_SOURCE_DIR "${libvgm_SOURCE_DIR}")
set(LIBVGM_INSTALL_INCLUDE_DIR "${CMAKE_INSTALL_INCLUDEDIR}/vgm")
set(LIBRARY_TYPE STATIC)
set(UTIL_LOADERS ON CACHE BOOL "" FORCE)
set(UTIL_THREADING OFF CACHE BOOL "" FORCE)
set(UTIL_CHARSET_CONV ON CACHE BOOL "" FORCE)
set(UTIL_CHARCNV_WINAPI ON CACHE BOOL "" FORCE)
set(UTIL_CHARCNV_ICONV OFF CACHE BOOL "" FORCE)
add_compile_definitions(VGM_LITTLE_ENDIAN HAVE_STDINT_H _CRT_SECURE_NO_WARNINGS)
foreach(folder utils emu player)
	add_subdirectory("${libvgm_SOURCE_DIR}/${folder}" "${libvgm_BINARY_DIR}/${folder}" EXCLUDE_FROM_ALL)
endforeach()

# Its sources raise warnings that only matter to its authors
foreach(library vgm-utils vgm-emu vgm-player)
	target_compile_options(${library} PRIVATE /w)
endforeach()

# Playing songs through the library, for the plugin and its tests
add_library(tegu_vgm STATIC stream.cpp)
tegu_target_defaults(tegu_vgm)
target_include_directories(tegu_vgm PUBLIC "${plugins_source_dir}")
target_link_libraries(tegu_vgm PUBLIC vgm-player vgm-emu vgm-utils tegu_plugin_util)

tegu_bundled_plugin(vgm SOURCES vgm_plugin.cpp LIBRARIES tegu_vgm)
tegu_plugin_part_test(vgm_stream tegu_vgm)
tegu_plugin_test(vgm)
