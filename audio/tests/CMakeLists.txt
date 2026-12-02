find_package(Python3 3.7 REQUIRED COMPONENTS Interpreter)

add_library(audio_test_pcm SHARED pcm_faults.cpp)
set_target_properties(audio_test_pcm PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO
)
target_compile_options(audio_test_pcm PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(audio_test_pcm PRIVATE ${ALSA_INCLUDE_DIRS})
target_link_libraries(audio_test_pcm PRIVATE ${CMAKE_DL_LIBS})

foreach(scenario IN ITEMS record-wav record-stdin discard playback-format playback-rejects-bad-wav playback-cancel
                          capture-xrun playback-xrun recovery-budget recovery-failure
                          progress-resets-recovery-budget)
    add_test(NAME audio.${scenario}
        COMMAND Python3::Interpreter -E "${CMAKE_CURRENT_SOURCE_DIR}/test_cli.py" ${scenario}
                "$<TARGET_FILE:rk3576_record>" "$<TARGET_FILE:rk3576_play>"
                "$<TARGET_FILE:audio_test_pcm>")
    set_tests_properties(audio.${scenario} PROPERTIES TIMEOUT 20)
endforeach()
