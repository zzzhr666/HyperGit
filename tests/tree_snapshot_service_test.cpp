#include "repository/tree_snapshot_service.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "object/blob.hpp"
#include "object/tree.hpp"
#include "storage/object_store.hpp"

namespace {

class TemporaryObjectStore {
public:
    TemporaryObjectStore() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-tree-snapshot-service-test-" +
             std::to_string(unique_suffix));
        std::filesystem::create_directories(path_);
    }

    ~TemporaryObjectStore() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    [[nodiscard]] const std::filesystem::path& path() const {
        return path_;
    }

private:
    std::filesystem::path path_;
};

hyper::ObjectId write_test_blob(
    const hyper::ObjectStore& object_store,
    const std::byte content
) {
    const auto object_id = hyper::write_blob(object_store, std::array{content});
    EXPECT_TRUE(object_id.has_value());
    return *object_id;
}

hyper::ObjectId write_test_tree(
    const hyper::ObjectStore& object_store,
    const std::initializer_list<hyper::TreeEntry> entries
) {
    hyper::Tree tree;
    for (const auto& entry : entries) {
        EXPECT_TRUE(tree.insert(entry));
    }
    const auto object_id = hyper::write_tree(object_store, tree);
    EXPECT_TRUE(object_id.has_value());
    return *object_id;
}

} // namespace

TEST(TreeSnapshotServiceTest, FlattensNestedTreesAndSortsByFullPath) {
    TemporaryObjectStore temporary_object_store;
    const hyper::ObjectStore object_store{temporary_object_store.path()};
    const auto readme_id = write_test_blob(object_store, std::byte{'r'});
    const auto main_id = write_test_blob(object_store, std::byte{'m'});
    const auto nested_id = write_test_blob(object_store, std::byte{'n'});

    const auto include_tree_id = write_test_tree(object_store, {
        {
            .mode = hyper::TreeEntryMode::RegularBlob,
            .name = "config.hpp",
            .object_id = nested_id,
        },
    });
    const auto src_tree_id = write_test_tree(object_store, {
        {
            .mode = hyper::TreeEntryMode::Directory,
            .name = "include",
            .object_id = include_tree_id,
        },
        {
            .mode = hyper::TreeEntryMode::ExecutableBlob,
            .name = "main.cpp",
            .object_id = main_id,
        },
    });
    const auto root_tree_id = write_test_tree(object_store, {
        {
            .mode = hyper::TreeEntryMode::RegularBlob,
            .name = "README.md",
            .object_id = readme_id,
        },
        {
            .mode = hyper::TreeEntryMode::Directory,
            .name = "src",
            .object_id = src_tree_id,
        },
    });

    const auto snapshot = hyper::read_tree_snapshot(object_store, root_tree_id);

    ASSERT_TRUE(snapshot.has_value());
    ASSERT_EQ(snapshot->size(), 3U);
    EXPECT_EQ((*snapshot)[0].path, "README.md");
    EXPECT_EQ((*snapshot)[0].mode, hyper::TreeEntryMode::RegularBlob);
    EXPECT_EQ((*snapshot)[0].object_id, readme_id);
    EXPECT_EQ(
        (*snapshot)[1].path,
        std::filesystem::path("src") / "include" / "config.hpp"
    );
    EXPECT_EQ((*snapshot)[1].mode, hyper::TreeEntryMode::RegularBlob);
    EXPECT_EQ((*snapshot)[1].object_id, nested_id);
    EXPECT_EQ((*snapshot)[2].path, std::filesystem::path("src") / "main.cpp");
    EXPECT_EQ((*snapshot)[2].mode, hyper::TreeEntryMode::ExecutableBlob);
    EXPECT_EQ((*snapshot)[2].object_id, main_id);
}

TEST(TreeSnapshotServiceTest, FailsWhenRootOrNestedTreeCannotBeRead) {
    TemporaryObjectStore temporary_object_store;
    const hyper::ObjectStore object_store{temporary_object_store.path()};
    const auto missing_tree = hyper::ObjectId::from_hex(
        "00112233445566778899aabbccddeeff"
        "0123456789abcdef0123456789abcdef"
    );
    ASSERT_TRUE(missing_tree.has_value());
    EXPECT_FALSE(hyper::read_tree_snapshot(object_store, *missing_tree).has_value());

    const auto missing_child_tree = hyper::ObjectId::from_hex(
        "ffeeddccbbaa99887766554433221100"
        "fedcba9876543210fedcba9876543210"
    );
    ASSERT_TRUE(missing_child_tree.has_value());
    const auto root_tree_id = write_test_tree(object_store, {
        {
            .mode = hyper::TreeEntryMode::Directory,
            .name = "missing",
            .object_id = *missing_child_tree,
        },
    });

    EXPECT_FALSE(hyper::read_tree_snapshot(object_store, root_tree_id).has_value());
}
