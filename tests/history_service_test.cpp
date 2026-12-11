#include "repository/history_service.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "index/staging.hpp"
#include "object/commit.hpp"
#include "object/object_id.hpp"
#include "object/tree.hpp"
#include "repository/commit_service.hpp"
#include "repository/repository.hpp"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-history-service-test-" + std::to_string(unique_suffix));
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

hyper::Repository initialized_repository(
    const std::filesystem::path& work_tree
) {
    EXPECT_TRUE(hyper::init_repository(work_tree));
    const auto repository = hyper::find_repository(work_tree);
    EXPECT_TRUE(repository.has_value());
    return *repository;
}

hyper::CommitSignature signature(const std::int64_t timestamp) {
    return {
        .name = "Ada Lovelace",
        .email = "ada@example.com",
        .timestamp = timestamp,
        .utc_offset_minutes = 8 * 60,
    };
}

hyper::ObjectId object_id_from_hex(const std::string_view hex) {
    const auto object_id = hyper::ObjectId::from_hex(hex);
    EXPECT_TRUE(object_id.has_value());
    return *object_id;
}

void write_file(
    const std::filesystem::path& path,
    const std::span<const std::byte> content
) {
    std::ofstream file(path, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    if (!content.empty()) {
        file.write(
            reinterpret_cast<const char*>(content.data()),
            static_cast<std::streamsize>(content.size())
        );
    }
    ASSERT_TRUE(file.good());
}

void stage(
    const hyper::Repository& repository,
    const std::filesystem::path& path
) {
    const auto entry = repository.index().stage_file(
        repository.work_tree,
        path
    );
    ASSERT_TRUE(entry.has_value());
    ASSERT_TRUE(repository.index().update(std::array{*entry},{}));
}

std::array<hyper::ObjectId, 2> create_linear_history(
    const hyper::Repository& repository
) {
    write_file(
        repository.work_tree / "file.txt",
        std::array{std::byte{'v'}, std::byte{'1'}}
    );
    stage(repository, "file.txt");
    const auto first = hyper::create_commit_from_index(
        repository,
        "first\n",
        signature(1),
        signature(1)
    );
    EXPECT_TRUE(first.has_value());

    write_file(
        repository.work_tree / "file.txt",
        std::array{std::byte{'v'}, std::byte{'2'}}
    );
    stage(repository, "file.txt");
    const auto second = hyper::create_commit_from_index(
        repository,
        "second\n",
        signature(2),
        signature(2)
    );
    EXPECT_TRUE(second.has_value());

    return {*first, *second};
}

} // namespace

TEST(HistoryServiceTest, ReturnsEmptyHistoryForUnbornHead) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());

    const auto history = hyper::read_history_from_head(repository);

    ASSERT_TRUE(history.has_value());
    EXPECT_TRUE(history->empty());
}

TEST(HistoryServiceTest, ReadsLinearHistoryNewestFirst) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto [first, second] = create_linear_history(repository);

    const auto history = hyper::read_history_from_head(repository);

    ASSERT_TRUE(history.has_value());
    ASSERT_EQ(history->size(), 2U);
    EXPECT_EQ((*history)[0].id, second);
    EXPECT_EQ((*history)[0].commit.message, "second\n");
    EXPECT_EQ(
        (*history)[0].commit.parents,
        std::vector<hyper::ObjectId>{first}
    );
    EXPECT_EQ((*history)[1].id, first);
    EXPECT_EQ((*history)[1].commit.message, "first\n");
    EXPECT_TRUE((*history)[1].commit.parents.empty());
}

TEST(HistoryServiceTest, ReadsLinearHistoryOldestFirst) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto [first, second] = create_linear_history(repository);

    const auto history = hyper::read_history_from_head(
        repository,
        hyper::HistoryOrder::OldestFirst
    );

    ASSERT_TRUE(history.has_value());
    ASSERT_EQ(history->size(), 2U);
    EXPECT_EQ((*history)[0].id, first);
    EXPECT_EQ((*history)[0].commit.message, "first\n");
    EXPECT_EQ((*history)[1].id, second);
    EXPECT_EQ((*history)[1].commit.message, "second\n");
}

TEST(HistoryServiceTest, FailsForMalformedHeadOrMissingHeadCommit) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());

    const auto head_reference = repository.references().read_head();
    ASSERT_TRUE(head_reference.has_value());
    const auto missing_commit = object_id_from_hex(
        "fedcba9876543210fedcba9876543210"
        "fedcba9876543210fedcba9876543210"
    );
    ASSERT_TRUE(repository.references().update(*head_reference, missing_commit));
    EXPECT_FALSE(hyper::read_history_from_head(repository).has_value());

    {
        std::ofstream head(
            repository.metadata_dir / hyper::HEADFileName,
            std::ios::binary | std::ios::trunc
        );
        ASSERT_TRUE(head.is_open());
        head << "broken\n";
        ASSERT_TRUE(head.good());
    }
    EXPECT_FALSE(hyper::read_history_from_head(repository).has_value());
}

TEST(HistoryServiceTest, RejectsMergeCommit) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto tree_id = hyper::write_tree(repository.objects(), hyper::Tree{});
    ASSERT_TRUE(tree_id.has_value());

    const hyper::Commit merge_commit{
        .tree = *tree_id,
        .parents = {
            object_id_from_hex(
                "00112233445566778899aabbccddeeff"
                "0123456789abcdef0123456789abcdef"
            ),
            object_id_from_hex(
                "ffeeddccbbaa99887766554433221100"
                "fedcba9876543210fedcba9876543210"
            ),
        },
        .author = signature(1),
        .committer = signature(1),
        .message = "merge\n",
    };
    const auto merge_id = hyper::write_commit(repository.objects(), merge_commit);
    ASSERT_TRUE(merge_id.has_value());

    const auto head_reference = repository.references().read_head();
    ASSERT_TRUE(head_reference.has_value());
    ASSERT_TRUE(repository.references().update(*head_reference, *merge_id));

    EXPECT_FALSE(hyper::read_history_from_head(repository).has_value());
}
