cmake_minimum_required(VERSION 3.22)
project(camera_aux_unlock CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(camera_aux_unlock SHARED src/main.cpp)
target_include_directories(camera_aux_unlock PRIVATE include)
target_compile_options(camera_aux_unlock PRIVATE -fvisibility=hidden -Wall -Wextra -Wno-unused-parameter)
if(ANDROID_ABI STREQUAL "arm64-v8a")
    target_link_options(camera_aux_unlock PRIVATE -Wl,-z,max-page-size=16384)
endif()
target_link_libraries(camera_aux_unlock log dl)
