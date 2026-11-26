# Builds the SDK's template plugin from scratch, as a plugin author does, with the SDK's CMake package
# in the source tree:
#   cmake -DSOURCE=<template folder> -DBUILD=<build folder> -DSDK=<folder of tegu-config.cmake> -DCOMPILER=<cl or clang-cl> -P build_sdk_template.cmake

file(REMOVE_RECURSE "${BUILD}")
execute_process(
	COMMAND "${CMAKE_COMMAND}" -S "${SOURCE}" -B "${BUILD}" -G Ninja -DCMAKE_BUILD_TYPE=Release
		"-DCMAKE_CXX_COMPILER=${COMPILER}" "-Dtegu_DIR=${SDK}"
	RESULT_VARIABLE configured)
if(NOT configured EQUAL 0)
	message(FATAL_ERROR "The template can't be configured")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${BUILD}" RESULT_VARIABLE built)
if(NOT built EQUAL 0)
	message(FATAL_ERROR "The template can't be built")
endif()
if(NOT EXISTS "${BUILD}/my_plugin.dll")
	message(FATAL_ERROR "The template built no my_plugin.dll")
endif()
