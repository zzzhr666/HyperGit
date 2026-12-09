#include "repository/status_service.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>

#include <gtest/gtest.h>

#include "repository/repository.hpp"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-status-service-test-" + std::to_string(unique_suffix));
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

class CurrentDirectoryGuard {
public:
    explicit CurrentDirectoryGuard(const std::filesystem::path& new_path)
        : original_path_(std::filesystem::current_path()) {
        std::filesystem::current_path(new_path);
    }

    ~CurrentDirectoryGuard() {
        std::error_code error;
        std::filesystem::current_path(original_path_, error);
    }

private:
    std::filesystem::path original_path_;
};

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

hyper::Repository initialized_repository(
    const std::filesystem::path& work_tree
) {
    EXPECT_TRUE(hyper::init_repository(work_tree));
    const auto repository = hyper::find_repository(work_tree);
    EXPECT_TRUE(repository.has_value());
    return *repository;
}

void stage_file(
    const hyper::Repository& repository,
    const std::filesystem::path& path
) {
    const auto entry = repository.index().stage_file(repository.work_tree, path);
    ASSERT_TRUE(entry.has_value());
    ASSERT_TRUE(repository.index().update(std::array{*entry}));
}

} // namespace

TEST(StatusServiceTest, ReportsCleanTrackedFileOutsideWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );
    write_file(repository.work_tree / "README.md", std::array{std::byte{'a'}});
    stage_file(repository, "README.md");

    CurrentDirectoryGuard current_directory_guard(temporary_directory.path());
    const auto changes = hyper::read_work_tree_changes(repository);

    ASSERT_TRUE(changes.has_value());
    EXPECT_TRUE(changes->empty());
}

TEST(StatusServiceTest, ReportsModifiedTrackedFileOutsideWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );
    write_file(repository.work_tree / "README.md", std::array{std::byte{'a'}});
    stage_file(repository, "README.md");
    write_file(repository.work_tree / "README.md", std::array{std::byte{'b'}});

    CurrentDirectoryGuard current_directory_guard(temporary_directory.path());
    const auto changes = hyper::read_work_tree_changes(repository);

    ASSERT_TRUE(changes.has_value());
    ASSERT_EQ(changes->size(), 1U);
    EXPECT_EQ(changes->front().path, "README.md");
    EXPECT_EQ(changes->front().kind, hyper::WorkTreeChangeKind::Modified);
}

TEST(StatusServiceTest, ReportsDeletedTrackedFile) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );
    const auto file_path = repository.work_tree / "README.md";
    write_file(file_path, std::array{std::byte{'a'}});
    stage_file(repository, "README.md");
    ASSERT_TRUE(std::filesystem::remove(file_path));

    const auto changes = hyper::read_work_tree_changes(repository);

    ASSERT_TRUE(changes.has_value());
    ASSERT_EQ(changes->size(), 1U);
    EXPECT_EQ(changes->front().path, "README.md");
    EXPECT_EQ(changes->front().kind, hyper::WorkTreeChangeKind::Deleted);
}

TEST(StatusServiceTest, ReturnsNoChangesWhenIndexDoesNotExist) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );

    const auto changes = hyper::read_work_tree_changes(repository);

    ASSERT_TRUE(changes.has_value());
    EXPECT_TRUE(changes->empty());
}
