cmake_minimum_required(VERSION 3.16)
project(rk3576_speech LANGUAGES CXX)

set(SHERPA_ONNX_ROOT "" CACHE PATH "sherpa-onnx SDK directory with include/ and lib/")
set(sherpa_header "${SHERPA_ONNX_ROOT}/include/sherpa-onnx/c-api/c-api.h")
set(sherpa_lib "${SHERPA_ONNX_ROOT}/lib/libsherpa-onnx-c-api.so")
if(NOT SHERPA_ONNX_ROOT OR NOT EXISTS "${sherpa_header}" OR NOT EXISTS "${sherpa_lib}")
    message(FATAL_ERROR "Set SHERPA_ONNX_ROOT to an SDK containing ${sherpa_header} and ${sherpa_lib}")
endif()

add_executable(m3_tts_worker m3_tts_worker.cpp)
add_executable(m3_asr_worker m3_asr_worker.cpp)

foreach(target IN ITEMS m3_tts_worker m3_asr_worker)
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
        CXX_EXTENSIONS NO
    )
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    target_include_directories(${target} SYSTEM PRIVATE "${SHERPA_ONNX_ROOT}/include")
    target_link_libraries(${target} PRIVATE "${sherpa_lib}")
endforeach()
