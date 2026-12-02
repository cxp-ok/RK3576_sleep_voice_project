cmake_minimum_required(VERSION 3.16)
project(rk3576_audio LANGUAGES CXX)

find_package(ALSA REQUIRED)

add_executable(rk3576_record record.cpp)
add_executable(rk3576_play play.cpp)

foreach(target IN ITEMS rk3576_record rk3576_play)
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
        CXX_EXTENSIONS NO
    )
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(${target} PRIVATE ALSA::ALSA)
endforeach()

option(BUILD_TESTING "Build the audio CLI tests" OFF)
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
