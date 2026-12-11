#include "repository/read_tree_service.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>

#include "index/cache.hpp"
#include "object/blob.hpp"
#include "object/tree.hpp"
#include "repository/repository.hpp"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() / ("hypergit-read-tree-service-test-" + std::to_string(unique_suffix));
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

hyper::Repository initialize_repository(const std::filesystem::path& work_tree) {
    EXPECT_TRUE(hyper::init_repository(work_tree));
    const auto repository = hyper::find_repository(work_tree);
    EXPECT_TRUE(repository.has_value());
    return repository.value();
}

hyper::CacheEntry make_entry(const std::filesystem::path& path, const std::byte marker) {
    hyper::CacheEntry entry{
        .modified_time_ns = 123,
        .file_size = 456,
        .path = path,
    };
    entry.obj_id.fill(marker);
    return entry;
}

hyper::ObjectId write_blob(const hyper::ObjectStore& object_store, const std::byte content) {
    const auto object_id = hyper::write_blob(object_store, std::array{content});
    EXPECT_TRUE(object_id.has_value());
    return object_id.value();
}

hyper::ObjectId write_tree(const hyper::ObjectStore& object_store, std::initializer_list<hyper::TreeEntry> entries) {
    hyper::Tree tree;
    for (const auto& entry : entries) {
        EXPECT_TRUE(tree.insert(entry));
    }
    const auto object_id = hyper::write_tree(object_store, tree);
    EXPECT_TRUE(object_id.has_value());
    return object_id.value();
}

void expect_preserved_index(const hyper::Repository& repository, const hyper::CacheEntry& expected_entry) {
    const auto index = repository.index().read();
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index.value().entries.size(), 1U);
    EXPECT_EQ(index.value().entries.front().path, expected_entry.path);
    EXPECT_EQ(index.value().entries.front().obj_id, expected_entry.obj_id);
    EXPECT_EQ(index.value().entries.front().modified_time_ns, expected_entry.modified_time_ns);
    EXPECT_EQ(index.value().entries.front().file_size, expected_entry.file_size);
}

} // namespace

TEST(ReadTreeServiceTest, ReplacesIndexWithSortedFlattenedTreeSnapshot) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    const auto readme_id = write_blob(repository.objects(), std::byte{'r'});
    const auto script_id = write_blob(repository.objects(), std::byte{'s'});
    const auto nested_tree_id = write_tree(repository.objects(), {
        {
            .mode = hyper::TreeEntryMode::ExecutableBlob,
            .name = "run",
            .object_id = script_id,
        },
    });
    const auto root_tree_id = write_tree(repository.objects(), {
        {
            .mode = hyper::TreeEntryMode::RegularBlob,
            .name = "README.md",
            .object_id = readme_id,
        },
        {
            .mode = hyper::TreeEntryMode::Directory,
            .name = "bin",
            .object_id = nested_tree_id,
        },
    });
    ASSERT_TRUE(repository.index().update(std::array{make_entry("obsolete.txt", std::byte{0xFF})},{}));

    ASSERT_TRUE(hyper::replace_index_from_tree(repository, root_tree_id,{}));

    const auto index = repository.index().read();
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index.value().entries.size(), 2U);

    const auto& readme = index.value().entries[0];
    EXPECT_EQ(readme.path, "README.md");
    EXPECT_EQ(readme.mode, hyper::FileMode::Regular);
    EXPECT_EQ(readme.obj_id, readme_id.data());
    EXPECT_EQ(readme.modified_time_ns, 0);
    EXPECT_EQ(readme.file_size, 0U);

    const auto& script = index.value().entries[1];
    EXPECT_EQ(script.path, std::filesystem::path("bin") / "run");
    EXPECT_EQ(script.mode, hyper::FileMode::Executable);
    EXPECT_EQ(script.obj_id, script_id.data());
    EXPECT_EQ(script.modified_time_ns, 0);
    EXPECT_EQ(script.file_size, 0U);
}

TEST(ReadTreeServiceTest, ReplacesExistingIndexWithValidEmptyIndexForEmptyTree) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    hyper::Tree empty_tree;
    const auto empty_tree_id = hyper::write_tree(repository.objects(), empty_tree);
    ASSERT_TRUE(empty_tree_id.has_value());
    ASSERT_TRUE(repository.index().update(std::array{make_entry("obsolete.txt", std::byte{0xFF})},{}));

    ASSERT_TRUE(hyper::replace_index_from_tree(repository, empty_tree_id.value(),{}));

    const auto index = repository.index().read();
    ASSERT_TRUE(index.has_value());
    EXPECT_TRUE(index.value().entries.empty());
}

TEST(ReadTreeServiceTest, SelectivelyRestoresRequestedEntriesAndRemovesPathsAbsentFromTree) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    const auto tree_blob_id = write_blob(repository.objects(), std::byte{'t'});
    const auto staged_blob_id = write_blob(repository.objects(), std::byte{'s'});
    const auto root_tree_id = write_tree(repository.objects(), {
        {
            .mode = hyper::TreeEntryMode::RegularBlob,
            .name = "tracked.txt",
            .object_id = tree_blob_id,
        },
    });
    auto tracked_entry = make_entry("tracked.txt", std::byte{0x00});
    tracked_entry.obj_id = staged_blob_id.data();
    const auto removed_entry = make_entry("removed.txt", std::byte{0xBB});
    const auto preserved_entry = make_entry("preserved.txt", std::byte{0xCC});
    ASSERT_TRUE(repository.index().update(
        std::array{tracked_entry, removed_entry, preserved_entry},
        {}
    ));
    const std::array paths = {
        std::filesystem::path("tracked.txt"),
        std::filesystem::path("removed.txt"),
    };

    ASSERT_TRUE(hyper::replace_index_from_tree(repository, root_tree_id, paths));

    const auto index = repository.index().read();
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index.value().entries.size(), 2U);
    EXPECT_EQ(index.value().entries[0].path, "preserved.txt");
    EXPECT_EQ(index.value().entries[0].obj_id, preserved_entry.obj_id);
    EXPECT_EQ(index.value().entries[1].path, "tracked.txt");
    EXPECT_EQ(index.value().entries[1].obj_id, tree_blob_id.data());
    EXPECT_EQ(index.value().entries[1].mode, hyper::FileMode::Regular);
    EXPECT_EQ(index.value().entries[1].modified_time_ns, 0);
    EXPECT_EQ(index.value().entries[1].file_size, 0U);
}

TEST(ReadTreeServiceTest, SelectiveRestoreRejectsPathMissingFromBothTreeAndIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    const auto root_tree_id = write_tree(repository.objects(), {});
    const auto existing_entry = make_entry("preserved.txt", std::byte{0xAA});
    ASSERT_TRUE(repository.index().update(std::array{existing_entry}, {}));
    const std::array paths = {std::filesystem::path("unknown.txt")};

    EXPECT_FALSE(hyper::replace_index_from_tree(repository, root_tree_id, paths));

    expect_preserved_index(repository, existing_entry);
}

TEST(ReadTreeServiceTest, SelectiveRestoreFailsWithoutExistingIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    const auto blob_id = write_blob(repository.objects(), std::byte{'b'});
    const auto root_tree_id = write_tree(repository.objects(), {
        {
            .mode = hyper::TreeEntryMode::RegularBlob,
            .name = "tracked.txt",
            .object_id = blob_id,
        },
    });
    const std::array paths = {std::filesystem::path("tracked.txt")};

    EXPECT_FALSE(hyper::replace_index_from_tree(repository, root_tree_id, paths));
    EXPECT_FALSE(repository.index().read().has_value());
}

TEST(ReadTreeServiceTest, RejectsMissingTreeWithoutReplacingExistingIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    const auto existing_entry = make_entry("preserved.txt", std::byte{0xAA});
    ASSERT_TRUE(repository.index().update(std::array{existing_entry},{}));
    const auto missing_tree_id = hyper::ObjectId::from_hex(
        "00112233445566778899aabbccddeeff"
        "0123456789abcdef0123456789abcdef"
    );
    ASSERT_TRUE(missing_tree_id.has_value());

    EXPECT_FALSE(hyper::replace_index_from_tree(repository, missing_tree_id.value(),{}));

    expect_preserved_index(repository, existing_entry);
}

TEST(ReadTreeServiceTest, RejectsBlobObjectWithoutReplacingExistingIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    const auto existing_entry = make_entry("preserved.txt", std::byte{0xAA});
    ASSERT_TRUE(repository.index().update(std::array{existing_entry},{}));
    const auto blob_id = write_blob(repository.objects(), std::byte{'b'});

    EXPECT_FALSE(hyper::replace_index_from_tree(repository, blob_id,{}));

    expect_preserved_index(repository, existing_entry);
}

TEST(ReadTreeServiceTest, RejectsUnreadableNestedTreeWithoutReplacingExistingIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    const auto existing_entry = make_entry("preserved.txt", std::byte{0xAA});
    ASSERT_TRUE(repository.index().update(std::array{existing_entry},{}));
    const auto missing_tree_id = hyper::ObjectId::from_hex(
        "ffeeddccbbaa99887766554433221100"
        "fedcba9876543210fedcba9876543210"
    );
    ASSERT_TRUE(missing_tree_id.has_value());
    const auto root_tree_id = write_tree(repository.objects(), {
        {
            .mode = hyper::TreeEntryMode::Directory,
            .name = "missing",
            .object_id = missing_tree_id.value(),
        },
    });

    EXPECT_FALSE(hyper::replace_index_from_tree(repository, root_tree_id,{}));

    expect_preserved_index(repository, existing_entry);
}
