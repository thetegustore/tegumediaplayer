cmake_minimum_required(VERSION 3.25)
project(my_plugin LANGUAGES CXX)

# Looks in the SDK folder that holds this template. For a copy kept elsewhere, set tegu_DIR to the SDK's cmake folder.
find_package(tegu REQUIRED CONFIG HINTS "${CMAKE_CURRENT_SOURCE_DIR}/../cmake")

tegu_add_plugin(my_plugin plugin.cpp)
