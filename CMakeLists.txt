cmake_minimum_required(VERSION 3.24)
project(RevoCoin VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
set(SECP256K1_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_BENCHMARK OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_EXHAUSTIVE_TESTS OFF CACHE BOOL "" FORCE)
set(SECP256K1_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(libsecp256k1
  GIT_REPOSITORY https://github.com/bitcoin-core/secp256k1.git
  GIT_TAG 1a53f4961f337b4d166c25fce72ef0dc88806618 # v0.7.1
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(libsecp256k1)

add_library(revocoin_core
  cpp/src/chain.cpp
  cpp/src/crypto.cpp
  cpp/src/wallet.cpp)
target_include_directories(revocoin_core PUBLIC cpp/include)
target_link_libraries(revocoin_core PUBLIC secp256k1 bcrypt)
if(MSVC)
  target_compile_options(revocoin_core PRIVATE /W4 /permissive-)
else()
  target_compile_options(revocoin_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(revocoin cpp/src/main.cpp)
target_link_libraries(revocoin PRIVATE revocoin_core)

enable_testing()
add_executable(revocoin_tests cpp/tests/core_tests.cpp)
target_link_libraries(revocoin_tests PRIVATE revocoin_core)
add_test(NAME revocoin_core_tests COMMAND revocoin_tests)

option(REVOCoin_BUILD_GUI "Build the Qt desktop wallet" OFF)
if(REVOCoin_BUILD_GUI)
  find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
  qt_standard_project_setup()
  qt_add_executable(revocoin-qt
    cpp/gui/main.cpp
    cpp/gui/main_window.cpp
    cpp/gui/main_window.hpp)
  target_link_libraries(revocoin-qt PRIVATE revocoin_core Qt6::Widgets)
endif()
