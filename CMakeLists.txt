cmake_minimum_required(VERSION 3.28)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(ThatRemnant2Mod VERSION 1.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The kit sits in external/xtkit unless XTKIT_DIR says where else, as a cache entry or in the environment.
set(XTKIT_DEFAULT "${CMAKE_CURRENT_SOURCE_DIR}/external/xtkit")
if(DEFINED ENV{XTKIT_DIR})
    file(TO_CMAKE_PATH "$ENV{XTKIT_DIR}" XTKIT_DEFAULT)
endif()
set(XTKIT_DIR "${XTKIT_DEFAULT}" CACHE PATH "The xtkit checkout the mod builds on.")
if(NOT EXISTS "${XTKIT_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "xtkit isn't at ${XTKIT_DIR}. Set XTKIT_DIR.")
endif()
add_subdirectory("${XTKIT_DIR}" xtkit)

xtkit_mod(ThatRemnant2Mod)
xtkit_unreal(ThatRemnant2Mod ENGINE 5.2 LAYOUT game/layout.h)

enable_testing()
add_executable(words_test EXCLUDE_FROM_ALL tests/words.cpp src/game/words.cpp)
target_include_directories(words_test PRIVATE src)
target_compile_options(words_test PRIVATE /W4 /WX /permissive- /utf-8)
add_test(NAME words COMMAND words_test)
