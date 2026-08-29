cmake_minimum_required(VERSION 3.16)
project(AndroidPersistentScreenCapture LANGUAGES CXX)

find_package(Threads REQUIRED)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(psc_protocol STATIC src/protocol.cpp)
target_include_directories(psc_protocol PUBLIC include)
target_compile_options(psc_protocol PRIVATE -Wall -Wextra -Werror -pedantic)

add_library(psc_actor STATIC src/capture_actor.cpp)
target_include_directories(psc_actor PUBLIC include src)
target_link_libraries(psc_actor PUBLIC psc_protocol Threads::Threads)
target_compile_options(psc_actor PRIVATE -Wall -Wextra -Werror -pedantic)

enable_testing()

add_executable(protocol_test tests/protocol_test.cpp)
target_link_libraries(protocol_test PRIVATE psc_protocol)
target_compile_options(protocol_test PRIVATE -Wall -Wextra -Werror -pedantic)
add_test(NAME protocol_test COMMAND protocol_test)

add_executable(capture_actor_test tests/capture_actor_test.cpp)
target_link_libraries(capture_actor_test PRIVATE psc_actor)
target_compile_options(capture_actor_test PRIVATE -Wall -Wextra -Werror -pedantic)
add_test(NAME capture_actor_test COMMAND capture_actor_test)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(psc_server_compile STATIC src/server.cpp)
    target_include_directories(psc_server_compile PRIVATE include src)
    target_link_libraries(psc_server_compile PRIVATE psc_actor)
    target_compile_definitions(psc_server_compile PRIVATE _GNU_SOURCE)
    target_compile_options(psc_server_compile PRIVATE -Wall -Wextra -Werror -pedantic)

    add_executable(pscctl_host_compile src/client_main.cpp)
    target_link_libraries(pscctl_host_compile PRIVATE psc_protocol)
    target_compile_options(pscctl_host_compile PRIVATE -Wall -Wextra -Werror -pedantic)
endif()
