cmake_minimum_required(VERSION 3.16)
project(PersistentScreenCaptureAppProcess LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(persistent_screencap_app_process SHARED
    app_process_jni.cpp
    ../src/capture_actor.cpp
    ../src/protocol.cpp
    ../src/server.cpp)
target_include_directories(persistent_screencap_app_process PRIVATE
    ../include
    ../src)
target_compile_definitions(persistent_screencap_app_process PRIVATE _GNU_SOURCE)
target_compile_options(persistent_screencap_app_process PRIVATE
    -Wall
    -Wextra
    -Werror)
target_link_libraries(persistent_screencap_app_process PRIVATE android log)

add_executable(persistent_screencap_ctl
    ../src/client_main.cpp
    ../src/protocol.cpp)
target_include_directories(persistent_screencap_ctl PRIVATE ../include)
target_compile_options(persistent_screencap_ctl PRIVATE -Wall -Wextra -Werror)
