#include "repository/work_tree_service.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

#include "index/cache.hpp"
#include "object/blob.hpp"
#include "object/tree.hpp"
#include "repository/repository.hpp"
#include "storage/object_store.hpp"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() / ("hypergit-work-tree-service-test-" + std::to_string(unique_suffix));
        std::filesystem::create_directories(path_);
    }

    ~TemporaryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    [[nodiscard]] const std::filesystem::path& path() const {
        return path_;
    }

private:
    std::filesystem::path path_;
};

void write_file(const std::filesystem::path& path, const std::span<const std::byte> content) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(file.is_open());
    if (!content.empty()) {
        file.write(reinterpret_cast<const char*>(content.data()), static_cast<std::streamsize>(content.size()));
    }
    ASSERT_TRUE(file.good());
}

std::vector<std::byte> read_file(const std::filesystem::path& path) {
    const auto size = std::filesystem::file_size(path);
    std::vector<std::byte> content(size);
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.is_open());
    if (size != 0) {
        file.read(reinterpret_cast<char*>(content.data()), static_cast<std::streamsize>(content.size()));
    }
    EXPECT_TRUE(file.good() || file.eof());
    return content;
}

hyper::Repository initialize_repository(const std::filesystem::path& work_tree) {
    EXPECT_TRUE(hyper::init_repository(work_tree));
    const auto repository = hyper::find_repository(work_tree);
    EXPECT_TRUE(repository.has_value());
    return repository.value();
}

hyper::CacheEntry make_cache_entry(const std::filesystem::path& path, const hyper::ObjectId& object_id) {
    return {
        .mode = hyper::FileMode::Regular,
        .obj_id = object_id.data(),
        .path = path,
    };
}

} // namespace

TEST(WorkTreeServiceTest, RestoresBinaryBlobIntoMissingNestedDirectories) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "work-tree";
    const hyper::ObjectStore object_store{temporary_directory.path() / "objects"};
    const std::array content{
        std::byte{0x00},
        std::byte{0x7F},
        std::byte{0xFF},
        std::byte{0x0A},
    };
    const auto object_id = hyper::write_blob(object_store, content);
    ASSERT_TRUE(object_id.has_value());

    ASSERT_TRUE(hyper::restore_work_tree_file(object_store, work_tree, "src/assets/data.bin", hyper::FileMode::Regular, object_id.value()));

    const auto restored_path = work_tree / "src" / "assets" / "data.bin";
    ASSERT_TRUE(std::filesystem::is_regular_file(restored_path));
    EXPECT_EQ(read_file(restored_path), std::vector<std::byte>(content.begin(), content.end()));
}

TEST(WorkTreeServiceTest, ReplacesExistingRegularFileWithBlobContent) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "work-tree";
    ASSERT_TRUE(std::filesystem::create_directories(work_tree));
    const hyper::ObjectStore object_store{temporary_directory.path() / "objects"};
    const std::array old_content{std::byte{'o'}, std::byte{'l'}, std::byte{'d'}};
    const std::array new_content{std::byte{'n'}, std::byte{'e'}, std::byte{'w'}};
    const auto target = work_tree / "file.txt";
    write_file(target, old_content);
    const auto object_id = hyper::write_blob(object_store, new_content);
    ASSERT_TRUE(object_id.has_value());

    ASSERT_TRUE(hyper::restore_work_tree_file(object_store, work_tree, "file.txt", hyper::FileMode::Regular, object_id.value()));

    EXPECT_EQ(read_file(target), std::vector<std::byte>(new_content.begin(), new_content.end()));
}

TEST(WorkTreeServiceTest, ReplacesTrackedFileWithDirectoryContainingTargetFile) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    constexpr std::array old_content = {std::byte{'o'}};
    constexpr std::array target_content = {std::byte{'t'}};
    write_file(repository.work_tree / "node", old_content);
    const auto old_id = hyper::write_blob(repository.objects(), old_content);
    const auto target_id = hyper::write_blob(repository.objects(), target_content);
    ASSERT_TRUE(old_id.has_value());
    ASSERT_TRUE(target_id.has_value());
    const std::array current_entries = {make_cache_entry("node", old_id.value())};
    const std::array target_entries = {
        hyper::TreeSnapshotEntry{
            .path = std::filesystem::path{"node"} / "child.txt",
            .mode = hyper::TreeEntryMode::RegularBlob,
            .object_id = target_id.value(),
        },
    };

    ASSERT_TRUE(hyper::replace_work_tree_from_snapshot(repository, current_entries, target_entries));

    EXPECT_TRUE(std::filesystem::is_directory(repository.work_tree / "node"));
    EXPECT_EQ(
        read_file(repository.work_tree / "node" / "child.txt"),
        std::vector<std::byte>(target_content.begin(), target_content.end())
    );
}

TEST(WorkTreeServiceTest, ReplacesTrackedDirectoryWithTargetFile) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    constexpr std::array old_content = {std::byte{'o'}};
    constexpr std::array target_content = {std::byte{'t'}};
    ASSERT_TRUE(std::filesystem::create_directory(repository.work_tree / "node"));
    write_file(repository.work_tree / "node" / "child.txt", old_content);
    const auto old_id = hyper::write_blob(repository.objects(), old_content);
    const auto target_id = hyper::write_blob(repository.objects(), target_content);
    ASSERT_TRUE(old_id.has_value());
    ASSERT_TRUE(target_id.has_value());
    const std::array current_entries = {make_cache_entry("node/child.txt", old_id.value())};
    const std::array target_entries = {
        hyper::TreeSnapshotEntry{
            .path = "node",
            .mode = hyper::TreeEntryMode::RegularBlob,
            .object_id = target_id.value(),
        },
    };

    ASSERT_TRUE(hyper::replace_work_tree_from_snapshot(repository, current_entries, target_entries));

    EXPECT_TRUE(std::filesystem::is_regular_file(repository.work_tree / "node"));
    EXPECT_EQ(
        read_file(repository.work_tree / "node"),
        std::vector<std::byte>(target_content.begin(), target_content.end())
    );
}

TEST(WorkTreeServiceTest, RestoresEmptyBlobAsEmptyFile) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "work-tree";
    const hyper::ObjectStore object_store{temporary_directory.path() / "objects"};
    const std::span<const std::byte> empty_content;
    const auto object_id = hyper::write_blob(object_store, empty_content);
    ASSERT_TRUE(object_id.has_value());

    ASSERT_TRUE(hyper::restore_work_tree_file(object_store, work_tree, "empty.txt", hyper::FileMode::Regular, object_id.value()));

    const auto restored_path = work_tree / "empty.txt";
    ASSERT_TRUE(std::filesystem::is_regular_file(restored_path));
    EXPECT_TRUE(read_file(restored_path).empty());
}

TEST(WorkTreeServiceTest, DoesNotModifyExistingFileWhenBlobCannotBeRead) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "work-tree";
    ASSERT_TRUE(std::filesystem::create_directories(work_tree));
    const hyper::ObjectStore object_store{temporary_directory.path() / "objects"};
    const std::array old_content{std::byte{'o'}, std::byte{'l'}, std::byte{'d'}};
    const auto target = work_tree / "preserved.txt";
    write_file(target, old_content);
    const auto missing_id = hyper::ObjectId::from_hex(
        "00112233445566778899aabbccddeeff"
        "0123456789abcdef0123456789abcdef"
    );
    ASSERT_TRUE(missing_id.has_value());

    EXPECT_FALSE(hyper::restore_work_tree_file(object_store, work_tree, "preserved.txt", hyper::FileMode::Regular, missing_id.value()));

    EXPECT_EQ(read_file(target), std::vector<std::byte>(old_content.begin(), old_content.end()));
}

TEST(WorkTreeServiceTest, DoesNotModifyExistingFileWhenObjectIsNotBlob) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "work-tree";
    ASSERT_TRUE(std::filesystem::create_directories(work_tree));
    const hyper::ObjectStore object_store{temporary_directory.path() / "objects"};
    const std::array old_content{std::byte{'o'}, std::byte{'l'}, std::byte{'d'}};
    const auto target = work_tree / "preserved.txt";
    write_file(target, old_content);
    hyper::Tree tree;
    const auto tree_id = hyper::write_tree(object_store, tree);
    ASSERT_TRUE(tree_id.has_value());

    EXPECT_FALSE(hyper::restore_work_tree_file(object_store, work_tree, "preserved.txt", hyper::FileMode::Regular, tree_id.value()));

    EXPECT_EQ(read_file(target), std::vector<std::byte>(old_content.begin(), old_content.end()));
}

TEST(WorkTreeServiceTest, RejectsUnsafePathsWithoutWritingOutsideWorkTreeOrMetadata) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "work-tree";
    ASSERT_TRUE(std::filesystem::create_directories(work_tree / ".hypergit"));
    const hyper::ObjectStore object_store{temporary_directory.path() / "objects"};
    const auto object_id = hyper::write_blob(object_store, std::array{std::byte{'x'}});
    ASSERT_TRUE(object_id.has_value());

    EXPECT_FALSE(hyper::restore_work_tree_file(object_store, work_tree, {}, hyper::FileMode::Regular, object_id.value()));
    EXPECT_FALSE(hyper::restore_work_tree_file(object_store, work_tree, "/absolute.txt", hyper::FileMode::Regular, object_id.value()));
    EXPECT_FALSE(hyper::restore_work_tree_file(object_store, work_tree, "../outside.txt", hyper::FileMode::Regular, object_id.value()));
    EXPECT_FALSE(hyper::restore_work_tree_file(object_store, work_tree, ".hypergit/internal", hyper::FileMode::Regular, object_id.value()));

    EXPECT_FALSE(std::filesystem::exists(temporary_directory.path() / "outside.txt"));
    EXPECT_FALSE(std::filesystem::exists(work_tree / "absolute.txt"));
    EXPECT_FALSE(std::filesystem::exists(work_tree / ".hypergit" / "internal"));
}

TEST(WorkTreeServiceTest, RejectsDirectoryAndSymbolicLinkTargets) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "work-tree";
    ASSERT_TRUE(std::filesystem::create_directories(work_tree / "directory"));
    const hyper::ObjectStore object_store{temporary_directory.path() / "objects"};
    const auto object_id = hyper::write_blob(object_store, std::array{std::byte{'x'}});
    ASSERT_TRUE(object_id.has_value());

    EXPECT_FALSE(hyper::restore_work_tree_file(object_store, work_tree, "directory", hyper::FileMode::Regular, object_id.value()));

    const auto outside_file = temporary_directory.path() / "outside.txt";
    write_file(outside_file, std::array{std::byte{'o'}});
    std::error_code error;
    std::filesystem::create_symlink(outside_file, work_tree / "link.txt", error);
    if (error) {
        GTEST_SKIP() << "symbolic links are unavailable: " << error.message();
    }

    EXPECT_FALSE(hyper::restore_work_tree_file(object_store, work_tree, "link.txt", hyper::FileMode::Regular, object_id.value()));
    EXPECT_EQ(read_file(outside_file), std::vector{std::byte{'o'}});
}

TEST(WorkTreeServiceTest, RejectsSymbolicLinkInParentPath) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "work-tree";
    const auto outside_directory = temporary_directory.path() / "outside";
    ASSERT_TRUE(std::filesystem::create_directories(work_tree));
    ASSERT_TRUE(std::filesystem::create_directories(outside_directory));
    const hyper::ObjectStore object_store{temporary_directory.path() / "objects"};
    const auto object_id = hyper::write_blob(object_store, std::array{std::byte{'x'}});
    ASSERT_TRUE(object_id.has_value());

    std::error_code error;
    std::filesystem::create_directory_symlink(outside_directory, work_tree / "linked-directory", error);
    if (error) {
        GTEST_SKIP() << "symbolic links are unavailable: " << error.message();
    }

    EXPECT_FALSE(hyper::restore_work_tree_file(object_store, work_tree, "linked-directory/file.txt", hyper::FileMode::Regular, object_id.value()));
    EXPECT_FALSE(std::filesystem::exists(outside_directory / "file.txt"));
}

#ifndef _WIN32
TEST(WorkTreeServiceTest, RestoresExecutablePermissionForExecutableEntry) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "work-tree";
    const hyper::ObjectStore object_store{temporary_directory.path() / "objects"};
    const auto object_id = hyper::write_blob(object_store, std::array{std::byte{'x'}});
    ASSERT_TRUE(object_id.has_value());

    ASSERT_TRUE(hyper::restore_work_tree_file(object_store, work_tree, "script", hyper::FileMode::Executable, object_id.value()));

    std::error_code error;
    const auto permissions = std::filesystem::status(work_tree / "script", error).permissions();
    ASSERT_FALSE(error);
    EXPECT_NE(permissions & std::filesystem::perms::owner_exec, std::filesystem::perms::none);
}

TEST(WorkTreeServiceTest, RemovesExecutablePermissionForRegularEntry) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "work-tree";
    ASSERT_TRUE(std::filesystem::create_directories(work_tree));
    const auto target = work_tree / "script";
    write_file(target, std::array{std::byte{'o'}});
    std::error_code error;
    std::filesystem::permissions(target, std::filesystem::perms::owner_exec, std::filesystem::perm_options::add, error);
    ASSERT_FALSE(error);

    const hyper::ObjectStore object_store{temporary_directory.path() / "objects"};
    const auto object_id = hyper::write_blob(object_store, std::array{std::byte{'r'}});
    ASSERT_TRUE(object_id.has_value());
    ASSERT_TRUE(hyper::restore_work_tree_file(object_store, work_tree, "script", hyper::FileMode::Regular, object_id.value()));

    const auto permissions = std::filesystem::status(target, error).permissions();
    ASSERT_FALSE(error);
    EXPECT_EQ(permissions & std::filesystem::perms::owner_exec, std::filesystem::perms::none);
}
#endif
