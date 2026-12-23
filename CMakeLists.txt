cmake_minimum_required(VERSION 3.24)
project(RevoCoin VERSION 0.7.5 LANGUAGES C CXX)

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

# The peer transport is ordinary HTTP plus JSON, so a node can be inspected
# with curl and the JavaScript and C++ implementations can sync with each
# other.  Both dependencies are header-only and pinned.
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(nlohmann_json
  GIT_REPOSITORY https://github.com/nlohmann/json.git
  GIT_TAG v3.11.3
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(nlohmann_json)

FetchContent_Declare(httplib
  GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
  GIT_TAG v0.18.3
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(httplib)

# mbedTLS supplies PBKDF2-HMAC-SHA256 and AES-256-GCM for passphrase-encrypted
# C++ wallets.  Only mbedcrypto is linked; the TLS and X.509 libraries are not
# used by RevoCoin.
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
FetchContent_Declare(mbedtls
  GIT_REPOSITORY https://github.com/Mbed-TLS/mbedtls.git
  GIT_TAG v3.6.8
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(mbedtls)

add_library(revocoin_core
  cpp/src/chain.cpp
  cpp/src/crypto.cpp
  cpp/src/hd.cpp
  cpp/src/market.cpp
  cpp/src/p2p.cpp
  cpp/src/payment_uri.cpp
  cpp/src/remote_mine.cpp
  cpp/src/wallet.cpp
  cpp/src/wallet_crypto.cpp)
target_include_directories(revocoin_core PUBLIC cpp/include)
target_link_libraries(revocoin_core PUBLIC secp256k1 bcrypt httplib::httplib nlohmann_json::nlohmann_json mbedcrypto)
if(MSVC)
  target_compile_options(revocoin_core PRIVATE /W4 /permissive-)
else()
  target_compile_options(revocoin_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(revocoin cpp/src/main.cpp)
target_link_libraries(revocoin PRIVATE revocoin_core)
target_compile_definitions(revocoin PRIVATE REVOCOIN_VERSION="${PROJECT_VERSION}")

enable_testing()
add_executable(revocoin_tests cpp/tests/core_tests.cpp)
target_link_libraries(revocoin_tests PRIVATE revocoin_core)
add_test(NAME revocoin_core_tests COMMAND revocoin_tests)

option(REVOCoin_BUILD_GUI "Build the Qt desktop wallet" OFF)
if(REVOCoin_BUILD_GUI)
  find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network)
  qt_standard_project_setup()
  qt_add_executable(revocoin-qt
    cpp/gui/main.cpp
    cpp/gui/main_window.cpp
    cpp/gui/main_window.hpp
    cpp/gui/theme.cpp
    cpp/gui/theme.hpp)
  target_link_libraries(revocoin-qt PRIVATE revocoin_core Qt6::Widgets Qt6::Network)
  target_compile_definitions(revocoin-qt PRIVATE REVOCOIN_VERSION="${PROJECT_VERSION}")
endif()
