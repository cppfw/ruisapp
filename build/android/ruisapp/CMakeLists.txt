# Sets the minimum version of CMake required to build your native library.
# This ensures that a certain set of CMake features is available to
# your build.

cmake_minimum_required(VERSION 3.4.1)

set(name ruisapp)
project(${name})

file(GLOB_RECURSE srcs "../../../src/*.cpp")
# the ruis_probe tool is not built for android
list(FILTER srcs EXCLUDE REGEX ".*src/probe/.*")

include(${ANDROID_GRADLE_NATIVE_BUNDLE_PLUGIN_MK})

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c++20")

#set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -D DEBUG")

add_library(
        # Specifies the name of the library.
        ${name}

        # Sets the library as a static library.
        STATIC

        # Provides a relative path to your source file(s).
        ${srcs}
    )

target_link_libraries(
        ${name}
        android log GLESv2 EGL ${ANDROID_GRADLE_NATIVE_MODULES}
    )
