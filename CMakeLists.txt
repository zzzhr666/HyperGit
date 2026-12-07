cmake_minimum_required(VERSION 3.20)
project(HyperGit)

# ---------------------------------------------------------------------------
# Project-wide settings
# ---------------------------------------------------------------------------

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------

find_package(OpenSSL REQUIRED)
find_package(GTest REQUIRED)

find_path(ZSTD_INCLUDE_DIR
        NAMES zstd.h
        REQUIRED
)

find_library(ZSTD_LIBRARY
        NAMES zstd libzstd
        REQUIRED
)

add_library(Zstd::Zstd UNKNOWN IMPORTED)
set_target_properties(Zstd::Zstd PROPERTIES
        IMPORTED_LOCATION "${ZSTD_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${ZSTD_INCLUDE_DIR}"
)

# ---------------------------------------------------------------------------
# Production sources
# ---------------------------------------------------------------------------

set(HYPERGIT_SOURCES
        src/serialization/binary_writer.cpp
        src/serialization/binary_reader.cpp
        src/index/cache_codec.cpp
        src/index/cache_file.cpp
        src/crypto/sha256.cpp
        src/object/object_id.cpp
        src/object/blob.cpp
        src/storage/object_store.cpp
        src/repository/repository.cpp
        src/storage/compression.cpp
        src/command/command.cpp
        src/index/staging.cpp
)

add_library(HyperGitCore STATIC
        ${HYPERGIT_SOURCES}
)

target_include_directories(HyperGitCore
        PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(HyperGitCore
        PRIVATE
        OpenSSL::Crypto
        Zstd::Zstd
)

add_executable(HyperGit main.cpp)
target_link_libraries(HyperGit PRIVATE HyperGitCore)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------

enable_testing()

add_executable(HyperGitTests
        tests/binary_writer_test.cpp
        tests/binary_reader_test.cpp
        tests/cache_codec_test.cpp
        tests/cache_file_test.cpp
        tests/blob_test.cpp
        tests/compression_test.cpp
        tests/object_store_test.cpp
        tests/repository_test.cpp
        tests/repository_discovery_test.cpp
        tests/repository_path_test.cpp
        tests/staging_test.cpp
        tests/index_update_test.cpp
        tests/sha256_test.cpp
        tests/command_test.cpp
)

target_link_libraries(HyperGitTests
        PRIVATE
        HyperGitCore
        GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(HyperGitTests)
