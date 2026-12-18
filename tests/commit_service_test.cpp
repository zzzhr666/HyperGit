#include "repository/commit_service.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>

#include "index/staging.hpp"
#include "object/commit.hpp"
#include "object/tree.hpp"
#include "repository/merge_state_service.hpp"
#include "repository/reference.hpp"
#include "repository/repository.hpp"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-commit-service-test-" + std::to_string(unique_suffix));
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

hyper::CommitSignature signature(
    const std::int64_t timestamp
) {
    return {
        .name = "Ada Lovelace",
        .email = "ada@example.com",
        .timestamp = timestamp,
        .utc_offset_minutes = 8 * 60,
    };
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

} // namespace

TEST(CommitServiceTest, CreatesInitialCommitFromIndexAndAdvancesHead) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    write_file(
        repository.work_tree / "README.md",
        std::array{std::byte{'h'}, std::byte{'i'}, std::byte{'\n'}}
    );
    stage(repository, "README.md");

    const auto commit_id = hyper::create_commit_from_index(
        repository,
        "Initial snapshot\n",
        signature(1'700'000'000),
        signature(1'700'000'001)
    );

    ASSERT_TRUE(commit_id.has_value());
    const auto head_reference = repository.references().read_head();
    ASSERT_TRUE(head_reference.has_value());
    const auto current = repository.references().read(*head_reference);
    ASSERT_TRUE(current.has_value());
    EXPECT_EQ(current->object_id, std::optional<hyper::ObjectId>{*commit_id});

    const auto commit = hyper::read_commit(repository.objects(), *commit_id);
    ASSERT_TRUE(commit.has_value());
    EXPECT_TRUE(commit->parents.empty());
    EXPECT_EQ(commit->message, "Initial snapshot\n");
    EXPECT_EQ(commit->author.timestamp, 1'700'000'000);
    EXPECT_EQ(commit->committer.timestamp, 1'700'000'001);

    const auto tree = hyper::read_tree(repository.objects(), commit->tree);
    ASSERT_TRUE(tree.has_value());
    ASSERT_EQ(tree->entries().size(), 1U);
    EXPECT_EQ(tree->entries().front().name, "README.md");
}

TEST(CommitServiceTest, UsesCurrentHeadCommitAsOnlyParent) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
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
    ASSERT_TRUE(first.has_value());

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

    ASSERT_TRUE(second.has_value());
    const auto commit = hyper::read_commit(repository.objects(), *second);
    ASSERT_TRUE(commit.has_value());
    EXPECT_EQ(commit->parents, std::vector<hyper::ObjectId>{*first});
}

TEST(CommitServiceTest, AppendsAdditionalParentsAfterCurrentHead) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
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
    ASSERT_TRUE(first.has_value());

    const auto first_commit = hyper::read_commit(repository.objects(), first.value());
    ASSERT_TRUE(first_commit.has_value());
    const auto other_parent = hyper::write_commit(
        repository.objects(),
        hyper::Commit{
            .tree = first_commit->tree,
            .parents = {},
            .author = signature(2),
            .committer = signature(2),
            .message = "other parent\n",
        }
    );
    ASSERT_TRUE(other_parent.has_value());

    write_file(
        repository.work_tree / "file.txt",
        std::array{std::byte{'v'}, std::byte{'2'}}
    );
    stage(repository, "file.txt");
    const std::array additional_parents{other_parent.value()};
    const auto merge_commit = hyper::create_commit_from_index(
        repository,
        "merge\n",
        signature(3),
        signature(3),
        additional_parents
    );

    ASSERT_TRUE(merge_commit.has_value());
    const auto commit = hyper::read_commit(
        repository.objects(),
        merge_commit.value()
    );
    ASSERT_TRUE(commit.has_value());
    EXPECT_EQ(
        commit->parents,
        (std::vector<hyper::ObjectId>{first.value(), other_parent.value()})
    );
}

TEST(CommitServiceTest, CreatesMergeCommitFromMergeHeadAndClearsMergeState) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    write_file(repository.work_tree / "file.txt", std::array{std::byte{'v'}, std::byte{'1'}});
    stage(repository, "file.txt");
    const auto ours = hyper::create_commit_from_index(repository, "ours\n", signature(1), signature(1));
    ASSERT_TRUE(ours.has_value());

    const auto ours_commit = hyper::read_commit(repository.objects(), ours.value());
    ASSERT_TRUE(ours_commit.has_value());
    const auto theirs = hyper::write_commit(
        repository.objects(),
        hyper::Commit{
            .tree = ours_commit->tree,
            .parents = {},
            .author = signature(2),
            .committer = signature(2),
            .message = "theirs\n",
        }
    );
    ASSERT_TRUE(theirs.has_value());
    ASSERT_TRUE(hyper::write_merge_head(repository, theirs.value()));

    write_file(repository.work_tree / "file.txt", std::array{std::byte{'v'}, std::byte{'2'}});
    stage(repository, "file.txt");
    const auto merge_commit = hyper::create_commit_from_index(repository, "merge\n", signature(3), signature(3));

    ASSERT_TRUE(merge_commit.has_value());
    const auto commit = hyper::read_commit(repository.objects(), merge_commit.value());
    ASSERT_TRUE(commit.has_value());
    EXPECT_EQ(commit->parents, (std::vector<hyper::ObjectId>{ours.value(), theirs.value()}));
    EXPECT_FALSE(hyper::read_merge_head(repository).has_value());
}

TEST(CommitServiceTest, PreservesMergeStateWhenCommitFails) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    write_file(repository.work_tree / "file.txt", std::array{std::byte{'v'}});
    stage(repository, "file.txt");
    const auto target = hyper::create_commit_from_index(repository, "target\n", signature(1), signature(1));
    ASSERT_TRUE(target.has_value());
    ASSERT_TRUE(hyper::write_merge_head(repository, target.value()));

    auto invalid_author = signature(2);
    invalid_author.email.clear();
    EXPECT_FALSE(hyper::create_commit_from_index(repository, "merge\n", invalid_author, signature(2)).has_value());

    EXPECT_EQ(hyper::read_merge_head(repository), std::optional<hyper::ObjectId>{target.value()});
}

TEST(CommitServiceTest, FailsWithoutIndexOrUsableHead) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    const auto author = signature(1);

    EXPECT_FALSE(hyper::create_commit_from_index(
        repository, "message\n", author, author
    ).has_value());

    write_file(
        repository.work_tree / "file.txt",
        std::array{std::byte{'x'}}
    );
    stage(repository, "file.txt");

    {
        std::ofstream head(
            repository.metadata_dir / "HEAD",
            std::ios::binary | std::ios::trunc
        );
        ASSERT_TRUE(head.is_open());
        head << "broken\n";
        ASSERT_TRUE(head.good());
    }
    EXPECT_FALSE(hyper::create_commit_from_index(
        repository, "message\n", author, author
    ).has_value());
}

TEST(CommitServiceTest, DoesNotAdvanceHeadWhenCommitCannotBeWritten) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(temporary_directory.path());
    write_file(
        repository.work_tree / "file.txt",
        std::array{std::byte{'x'}}
    );
    stage(repository, "file.txt");

    auto invalid_author = signature(1);
    invalid_author.email.clear();
    const auto committer = signature(1);

    EXPECT_FALSE(hyper::create_commit_from_index(
        repository,
        "message\n",
        invalid_author,
        committer
    ).has_value());

    const auto head_reference = repository.references().read_head();
    ASSERT_TRUE(head_reference.has_value());
    const auto current = repository.references().read(*head_reference);
    ASSERT_TRUE(current.has_value());
    EXPECT_FALSE(current->object_id.has_value());
}
