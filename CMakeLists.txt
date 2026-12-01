cmake_minimum_required(VERSION 3.16)

project(ai_robot LANGUAGES CXX)

add_executable(ai_robot software/src/main.cpp)
set_target_properties(ai_robot PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO
)

include(CTest)
if(BUILD_TESTING)
    add_test(NAME ai_robot_smoke COMMAND ai_robot)
    set_tests_properties(ai_robot_smoke PROPERTIES TIMEOUT 5)
endif()

option(AI_ROBOT_ENABLE_AUDIO_PLAYBACK "Build the F001 WAV playback CLI" OFF)
option(AI_ROBOT_ENABLE_AUDIO_CAPTURE "Build the F002 WAV capture CLI" OFF)
option(AI_ROBOT_ENABLE_AUDIO_LOOPBACK "Build the F003 in-memory PCM loopback CLI" OFF)

if(AI_ROBOT_ENABLE_AUDIO_PLAYBACK AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "Audio playback requires a Linux target with ALSA.")
endif()
if(AI_ROBOT_ENABLE_AUDIO_CAPTURE AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "Audio capture requires a Linux target with ALSA.")
endif()

if(AI_ROBOT_ENABLE_AUDIO_LOOPBACK AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "Audio loopback requires a Linux target with ALSA.")
endif()

if(AI_ROBOT_ENABLE_AUDIO_PLAYBACK OR AI_ROBOT_ENABLE_AUDIO_CAPTURE OR AI_ROBOT_ENABLE_AUDIO_LOOPBACK)
    find_package(ALSA REQUIRED)
    add_library(ai_robot_pcm_device STATIC software/src/audio/pcm_device.cpp)
    set_target_properties(ai_robot_pcm_device PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
        CXX_EXTENSIONS NO
    )
    target_link_libraries(ai_robot_pcm_device PUBLIC ALSA::ALSA)

    if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
    endif()
endif()

if(AI_ROBOT_ENABLE_AUDIO_PLAYBACK OR AI_ROBOT_ENABLE_AUDIO_CAPTURE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SNDFILE REQUIRED IMPORTED_TARGET sndfile)
endif()

if(AI_ROBOT_ENABLE_AUDIO_PLAYBACK)
    add_executable(ai_robot_play_wav
        software/src/audio/play_wav_main.cpp
        software/src/audio/wav_playback.cpp
    )
    set_target_properties(ai_robot_play_wav PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
        CXX_EXTENSIONS NO
    )
    target_link_libraries(ai_robot_play_wav PRIVATE ai_robot_pcm_device PkgConfig::SNDFILE)

    if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
        foreach(mode IN ITEMS valid invalid)
            add_test(NAME audio_playback_${mode}
                COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/audio_playback_test.py"
                    "${mode}" "$<TARGET_FILE:ai_robot_play_wav>"
            )
            set_tests_properties(audio_playback_${mode} PROPERTIES TIMEOUT 30)
        endforeach()
    endif()
endif()

if(AI_ROBOT_ENABLE_AUDIO_CAPTURE)
    add_executable(ai_robot_record_wav
        software/src/audio/record_wav_main.cpp
        software/src/audio/wav_capture.cpp
    )
    set_target_properties(ai_robot_record_wav PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
        CXX_EXTENSIONS NO
    )
    target_link_libraries(ai_robot_record_wav PRIVATE ai_robot_pcm_device PkgConfig::SNDFILE)

    if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
        add_test(NAME audio_capture
            COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/audio_capture_test.py"
                "$<TARGET_FILE:ai_robot_record_wav>"
        )
        set_tests_properties(audio_capture PROPERTIES TIMEOUT 30)
    endif()
endif()

if(AI_ROBOT_ENABLE_AUDIO_LOOPBACK)
    add_library(ai_robot_pcm_audio STATIC software/src/audio/pcm_audio.cpp)
    set_target_properties(ai_robot_pcm_audio PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
        CXX_EXTENSIONS NO
    )
    target_include_directories(ai_robot_pcm_audio PUBLIC software/src/audio)
    target_compile_features(ai_robot_pcm_audio PUBLIC cxx_std_17)
    target_link_libraries(ai_robot_pcm_audio PRIVATE ai_robot_pcm_device)

    add_executable(ai_robot_loopback_pcm software/src/audio/loopback_pcm_main.cpp)
    set_target_properties(ai_robot_loopback_pcm PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
        CXX_EXTENSIONS NO
    )
    target_link_libraries(ai_robot_loopback_pcm PRIVATE ai_robot_pcm_audio)

    if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
        add_executable(ai_robot_pcm_test_driver tests/pcm_audio_test_driver.cpp)
        set_target_properties(ai_robot_pcm_test_driver PROPERTIES
            CXX_STANDARD 17
            CXX_STANDARD_REQUIRED YES
            CXX_EXTENSIONS NO
        )
        target_link_libraries(ai_robot_pcm_test_driver PRIVATE ai_robot_pcm_audio ALSA::ALSA)
        add_test(NAME audio_loopback
            COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/pcm_audio_test.py"
                "$<TARGET_FILE:ai_robot_loopback_pcm>" "$<TARGET_FILE:ai_robot_pcm_test_driver>"
        )
        set_tests_properties(audio_loopback PROPERTIES TIMEOUT 30)
    endif()
endif()
