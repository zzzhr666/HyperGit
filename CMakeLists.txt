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
        serialization/binary_writer.cpp
        serialization/binary_reader.cpp
        index/cache_codec.cpp
        index/cache_file.cpp
        index/staging.cpp
        crypto/sha256.cpp
        object/object_id.cpp
        object/blob.cpp
        object/tree.cpp
        object/commit.cpp
        storage/object_store.cpp
        storage/compression.cpp
        repository/repository.cpp
        repository/repository_path.cpp
        repository/reference.cpp
        repository/config.cpp
        repository/commit_service.cpp
        repository/history_service.cpp
        command/command.cpp
        utility/temp_file_guard.cpp
        repository/status_service.cpp
        repository/tree_snapshot_service.cpp
        object/object.cpp
        repository/read_tree_service.cpp
        repository/work_tree_service.cpp
        repository/restore_service.cpp
        repository/restore_service.hpp
        repository/branch_service.cpp
        repository/switch_service.cpp
        repository/ignore_rules.cpp
        utility/glob.cpp
        repository/work_tree_scan.cpp
        repository/work_tree_safety.cpp
        repository/merge_base_service.cpp
        repository/merge_analysis_service.cpp
        repository/tree_merge_service.cpp
        repository/blob_conflict_service.cpp
        repository/merge_service.cpp
        repository/merge_state_service.cpp
)

add_library(HyperGitCore STATIC
        ${HYPERGIT_SOURCES}
)

target_include_directories(HyperGitCore
        PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(HyperGitCore
        PRIVATE
        OpenSSL::Crypto
        Zstd::Zstd
)

add_executable(hyperGit main.cpp)
target_link_libraries(hyperGit PRIVATE HyperGitCore)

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
        tests/object_test.cpp
        tests/tree_test.cpp
        tests/commit_test.cpp
        tests/compression_test.cpp
        tests/object_store_test.cpp
        tests/repository_test.cpp
        tests/reference_test.cpp
        tests/ignore_rules_test.cpp
        tests/work_tree_scan_test.cpp
        tests/config_test.cpp
        tests/commit_service_test.cpp
        tests/history_service_test.cpp
        tests/merge_base_service_test.cpp
        tests/merge_analysis_service_test.cpp
        tests/tree_merge_service_test.cpp
        tests/blob_conflict_service_test.cpp
        tests/merge_service_test.cpp
        tests/merge_state_service_test.cpp
        tests/status_service_test.cpp
        tests/tree_snapshot_service_test.cpp
        tests/read_tree_service_test.cpp
        tests/work_tree_service_test.cpp
        tests/restore_service_test.cpp
        tests/switch_service_test.cpp
        tests/repository_discovery_test.cpp
        tests/repository_path_test.cpp
        tests/staging_test.cpp
        tests/index_update_test.cpp
        tests/sha256_test.cpp
        tests/object_id_test.cpp
        tests/command_test.cpp
)

target_link_libraries(HyperGitTests
        PRIVATE
        HyperGitCore
        GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(HyperGitTests)
