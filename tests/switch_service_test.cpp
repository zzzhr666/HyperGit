#include "repository/switch_service.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "index/cache_file.hpp"
#include "index/staging.hpp"
#include "object/blob.hpp"
#include "object/commit.hpp"
#include "repository/branch_service.hpp"
#include "repository/commit_service.hpp"
#include "repository/repository.hpp"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() / ("hypergit-switch-service-test-" + std::to_string(unique_suffix));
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

struct SwitchableRepository {
    hyper::Repository repository;
    hyper::ObjectId feature_commit;
    hyper::ObjectId main_commit;
};

hyper::CommitSignature signature(const std::int64_t timestamp) {
    return {
        .name = "Ada Lovelace",
        .email = "ada@example.com",
        .timestamp = timestamp,
        .utc_offset_minutes = 8 * 60,
    };
}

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

void stage(const hyper::Repository& repository, const std::filesystem::path& path) {
    const auto entry = repository.index().stage_file(repository.work_tree, path);
    ASSERT_TRUE(entry.has_value());
    ASSERT_TRUE(repository.index().update(std::array{entry.value()}, {}));
}

std::optional<SwitchableRepository> create_switchable_repository(const std::filesystem::path& work_tree) {
    if (!hyper::init_repository(work_tree)) {
        return std::nullopt;
    }
    const auto repository_opt = hyper::find_repository(work_tree);
    if (!repository_opt.has_value()) {
        return std::nullopt;
    }
    auto repository = repository_opt.value();

    constexpr std::array feature_content = {
        std::byte{'f'},
        std::byte{'e'},
        std::byte{'a'},
        std::byte{'t'},
        std::byte{'u'},
        std::byte{'r'},
        std::byte{'e'},
    };
    write_file(repository.work_tree / "tracked.txt", feature_content);
    stage(repository, "tracked.txt");
    const auto feature_commit = hyper::create_commit_from_index(repository, "feature base\n", signature(1), signature(1));
    if (!feature_commit.has_value() || !hyper::create_branch(repository, "feature")) {
        return std::nullopt;
    }

    constexpr std::array main_content = {
        std::byte{'m'},
        std::byte{'a'},
        std::byte{'i'},
        std::byte{'n'},
    };
    write_file(repository.work_tree / "main-only.txt", std::array{std::byte{'x'}});
    stage(repository, "main-only.txt");
    if (!std::filesystem::remove(repository.work_tree / "tracked.txt")) {
        return std::nullopt;
    }
    const std::array<std::filesystem::path, 1> removals = {"tracked.txt"};
    if (!repository.index().update({}, removals)) {
        return std::nullopt;
    }
    const auto main_commit = hyper::create_commit_from_index(repository, "main update\n", signature(2), signature(2));
    if (!main_commit.has_value()) {
        return std::nullopt;
    }

    return SwitchableRepository{
        .repository = std::move(repository),
        .feature_commit = feature_commit.value(),
        .main_commit = main_commit.value(),
    };
}

std::optional<hyper::ObjectId> current_head_id(const hyper::Repository& repository) {
    const auto head_path = repository.references().read_head();
    if (!head_path.has_value()) {
        return std::nullopt;
    }
    const auto head = repository.references().read(head_path.value());
    if (!head.has_value()) {
        return std::nullopt;
    }
    return head.value().object_id;
}

} // namespace

TEST(SwitchServiceTest, SwitchesCleanRepositoryAndMakesWorkTreeAndIndexMatchTargetBranch) {
    const TemporaryDirectory temporary_directory;
    const auto setup_opt = create_switchable_repository(temporary_directory.path() / "repository");
    ASSERT_TRUE(setup_opt.has_value());
    const auto& setup = setup_opt.value();

    ASSERT_TRUE(hyper::switch_branch(setup.repository, "feature"));

    const auto head_path = setup.repository.references().read_head();
    ASSERT_TRUE(head_path.has_value());
    EXPECT_EQ(head_path.value(), std::filesystem::path("refs/heads/feature"));
    EXPECT_EQ(current_head_id(setup.repository), std::optional<hyper::ObjectId>{setup.feature_commit});

    EXPECT_EQ(
        read_file(setup.repository.work_tree / "tracked.txt"),
        std::vector<std::byte>({
            std::byte{'f'},
            std::byte{'e'},
            std::byte{'a'},
            std::byte{'t'},
            std::byte{'u'},
            std::byte{'r'},
            std::byte{'e'},
        })
    );
    EXPECT_FALSE(std::filesystem::exists(setup.repository.work_tree / "main-only.txt"));

    const auto index = setup.repository.index().read();
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index.value().entries.size(), 1U);
    EXPECT_EQ(index.value().entries.front().path, "tracked.txt");
    const auto tracked_id = hyper::calculate_blob_id_from_file(setup.repository.work_tree / "tracked.txt");
    ASSERT_TRUE(tracked_id.has_value());
    EXPECT_EQ(hyper::ObjectId::from_digest(index.value().entries.front().obj_id), tracked_id);
}

TEST(SwitchServiceTest, RejectsTrackedWorkingTreeModificationWithoutChangingBranchOrIndex) {
    const TemporaryDirectory temporary_directory;
    const auto setup_opt = create_switchable_repository(temporary_directory.path() / "repository");
    ASSERT_TRUE(setup_opt.has_value());
    const auto& setup = setup_opt.value();
    constexpr std::array local_content = {
        std::byte{'l'},
        std::byte{'o'},
        std::byte{'c'},
        std::byte{'a'},
        std::byte{'l'},
    };
    write_file(setup.repository.work_tree / "main-only.txt", local_content);

    EXPECT_FALSE(hyper::switch_branch(setup.repository, "feature"));

    const auto head_path = setup.repository.references().read_head();
    ASSERT_TRUE(head_path.has_value());
    EXPECT_EQ(head_path.value(), std::filesystem::path("refs/heads/main"));
    EXPECT_EQ(current_head_id(setup.repository), std::optional<hyper::ObjectId>{setup.main_commit});
    EXPECT_EQ(read_file(setup.repository.work_tree / "main-only.txt"), std::vector<std::byte>(local_content.begin(), local_content.end()));

    const auto index = setup.repository.index().read();
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index.value().entries.size(), 1U);
}

TEST(SwitchServiceTest, RejectsStagedChangesButPreservesUntrackedFiles) {
    const TemporaryDirectory temporary_directory;
    const auto staged_setup_opt = create_switchable_repository(temporary_directory.path() / "staged");
    ASSERT_TRUE(staged_setup_opt.has_value());
    const auto& staged_setup = staged_setup_opt.value();
    write_file(staged_setup.repository.work_tree / "main-only.txt", std::array{std::byte{'s'}});
    stage(staged_setup.repository, "main-only.txt");

    EXPECT_FALSE(hyper::switch_branch(staged_setup.repository, "feature"));
    EXPECT_EQ(current_head_id(staged_setup.repository), std::optional<hyper::ObjectId>{staged_setup.main_commit});

    const auto untracked_setup_opt = create_switchable_repository(temporary_directory.path() / "untracked");
    ASSERT_TRUE(untracked_setup_opt.has_value());
    const auto& untracked_setup = untracked_setup_opt.value();
    constexpr std::array untracked_content = {
        std::byte{'u'},
        std::byte{'n'},
        std::byte{'t'},
        std::byte{'r'},
        std::byte{'a'},
        std::byte{'c'},
        std::byte{'k'},
        std::byte{'e'},
        std::byte{'d'},
    };
    write_file(untracked_setup.repository.work_tree / "untracked.txt", untracked_content);

    EXPECT_TRUE(hyper::switch_branch(untracked_setup.repository, "feature"));
    EXPECT_EQ(current_head_id(untracked_setup.repository), std::optional<hyper::ObjectId>{untracked_setup.feature_commit});
    EXPECT_EQ(
        read_file(untracked_setup.repository.work_tree / "untracked.txt"),
        std::vector<std::byte>(untracked_content.begin(), untracked_content.end())
    );
}

TEST(SwitchServiceTest, RejectsUntrackedFileThatWouldBeOverwrittenByTargetBranch) {
    const TemporaryDirectory temporary_directory;
    const auto setup_opt = create_switchable_repository(temporary_directory.path() / "repository");
    ASSERT_TRUE(setup_opt.has_value());
    const auto& setup = setup_opt.value();
    write_file(setup.repository.work_tree / "tracked.txt", std::array{std::byte{'l'}, std::byte{'o'}, std::byte{'c'}, std::byte{'a'}, std::byte{'l'}});

    EXPECT_FALSE(hyper::switch_branch(setup.repository, "feature"));

    EXPECT_EQ(current_head_id(setup.repository), std::optional<hyper::ObjectId>{setup.main_commit});
    EXPECT_EQ(
        read_file(setup.repository.work_tree / "tracked.txt"),
        std::vector<std::byte>({
            std::byte{'l'},
            std::byte{'o'},
            std::byte{'c'},
            std::byte{'a'},
            std::byte{'l'},
        })
    );
}

TEST(SwitchServiceTest, RejectsMissingBranchWithoutChangingRepositoryState) {
    const TemporaryDirectory temporary_directory;
    const auto setup_opt = create_switchable_repository(temporary_directory.path() / "repository");
    ASSERT_TRUE(setup_opt.has_value());
    const auto& setup = setup_opt.value();

    EXPECT_FALSE(hyper::switch_branch(setup.repository, "missing"));

    const auto head_path = setup.repository.references().read_head();
    ASSERT_TRUE(head_path.has_value());
    EXPECT_EQ(head_path.value(), std::filesystem::path("refs/heads/main"));
    EXPECT_EQ(current_head_id(setup.repository), std::optional<hyper::ObjectId>{setup.main_commit});
    EXPECT_TRUE(std::filesystem::exists(setup.repository.work_tree / "main-only.txt"));
}
