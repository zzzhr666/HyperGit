#include "repository/status_service.hpp"

#include <array>
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "index/cache_file.hpp"
#include "object/commit.hpp"
#include "repository/commit_service.hpp"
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
    ASSERT_TRUE(repository.index().update(std::array{*entry},{}));
}

hyper::CommitSignature signature(const std::int64_t timestamp) {
    return {
        .name = "Ada Lovelace",
        .email = "ada@example.com",
        .timestamp = timestamp,
        .utc_offset_minutes = 0,
    };
}

hyper::ObjectId commit_index(
    const hyper::Repository& repository,
    const std::string_view message
) {
    const auto object_id = hyper::create_commit_from_index(
        repository,
        message,
        signature(1),
        signature(1), {}
    );
    EXPECT_TRUE(object_id.has_value());
    return *object_id;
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

TEST(StatusServiceTest, ReportsAllIndexEntriesAddedForUnbornHead) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );
    write_file(repository.work_tree / "z.txt", std::array{std::byte{'z'}});
    write_file(repository.work_tree / "a.txt", std::array{std::byte{'a'}});
    stage_file(repository, "z.txt");
    stage_file(repository, "a.txt");

    const auto changes = hyper::read_index_change_from_HEAD(repository);

    ASSERT_TRUE(changes.has_value());
    ASSERT_EQ(changes->size(), 2U);
    EXPECT_EQ((*changes)[0].path, "a.txt");
    EXPECT_EQ((*changes)[0].kind, hyper::IndexChangeKind::Added);
    EXPECT_EQ((*changes)[1].path, "z.txt");
    EXPECT_EQ((*changes)[1].kind, hyper::IndexChangeKind::Added);
}

TEST(StatusServiceTest, ReportsNoIndexChangesWhenIndexMatchesHead) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );
    write_file(repository.work_tree / "README.md", std::array{std::byte{'r'}});
    stage_file(repository, "README.md");
    commit_index(repository, "baseline");

    const auto changes = hyper::read_index_change_from_HEAD(repository);

    ASSERT_TRUE(changes.has_value());
    EXPECT_TRUE(changes->empty());
}

TEST(StatusServiceTest, ReportsAddedModifiedAndDeletedIndexChangesFromHead) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );
    write_file(repository.work_tree / "deleted.txt", std::array{std::byte{'d'}});
    write_file(repository.work_tree / "modified.txt", std::array{std::byte{'m'}});
    stage_file(repository, "deleted.txt");
    stage_file(repository, "modified.txt");
    commit_index(repository, "baseline");

    write_file(repository.work_tree / "modified.txt", std::array{std::byte{'x'}});
    write_file(repository.work_tree / "added.txt", std::array{std::byte{'a'}});
    stage_file(repository, "modified.txt");
    stage_file(repository, "added.txt");

    auto index = repository.index().read();
    ASSERT_TRUE(index.has_value());
    std::erase_if(index->entries, [](const hyper::CacheEntry& entry) {
        return entry.path == "deleted.txt";
    });
    ASSERT_TRUE(hyper::cache::write_cache_file(
        repository.metadata_dir / hyper::IndexFileName,
        *index
    ));

    const auto changes = hyper::read_index_change_from_HEAD(repository);

    ASSERT_TRUE(changes.has_value());
    ASSERT_EQ(changes->size(), 3U);
    EXPECT_EQ((*changes)[0].path, "added.txt");
    EXPECT_EQ((*changes)[0].kind, hyper::IndexChangeKind::Added);
    EXPECT_EQ((*changes)[1].path, "deleted.txt");
    EXPECT_EQ((*changes)[1].kind, hyper::IndexChangeKind::Deleted);
    EXPECT_EQ((*changes)[2].path, "modified.txt");
    EXPECT_EQ((*changes)[2].kind, hyper::IndexChangeKind::Modified);
}

TEST(StatusServiceTest, ReportsModeOnlyChangeAsModified) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );
    write_file(repository.work_tree / "script", std::array{std::byte{'x'}});
    stage_file(repository, "script");
    commit_index(repository, "baseline");

    auto index = repository.index().read();
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 1U);
    index->entries.front().mode = hyper::FileMode::Executable;
    ASSERT_TRUE(hyper::cache::write_cache_file(
        repository.metadata_dir / hyper::IndexFileName,
        *index
    ));

    const auto changes = hyper::read_index_change_from_HEAD(repository);

    ASSERT_TRUE(changes.has_value());
    ASSERT_EQ(changes->size(), 1U);
    EXPECT_EQ(changes->front().path, "script");
    EXPECT_EQ(changes->front().kind, hyper::IndexChangeKind::Modified);
}

TEST(StatusServiceTest, ReportsHeadEntriesDeletedWhenIndexDoesNotExist) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );
    write_file(repository.work_tree / "README.md", std::array{std::byte{'r'}});
    stage_file(repository, "README.md");
    commit_index(repository, "baseline");
    ASSERT_TRUE(std::filesystem::remove(
        repository.metadata_dir / hyper::IndexFileName
    ));

    const auto changes = hyper::read_index_change_from_HEAD(repository);

    ASSERT_TRUE(changes.has_value());
    ASSERT_EQ(changes->size(), 1U);
    EXPECT_EQ(changes->front().path, "README.md");
    EXPECT_EQ(changes->front().kind, hyper::IndexChangeKind::Deleted);
}

TEST(StatusServiceTest, FindsUntrackedRegularFilesRecursivelyInPathOrder) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );
    ASSERT_TRUE(std::filesystem::create_directories(
        repository.work_tree / "docs" / "reference"
    ));
    write_file(repository.work_tree / "z.txt", std::array{std::byte{'z'}});
    write_file(repository.work_tree / "a.txt", std::array{std::byte{'a'}});
    write_file(
        repository.work_tree / "docs" / "guide.txt",
        std::array{std::byte{'g'}}
    );
    write_file(
        repository.work_tree / "docs" / "reference" / "api.txt",
        std::array{std::byte{'r'}}
    );

    const auto files = hyper::read_untracked_files(repository);

    ASSERT_TRUE(files.has_value());
    EXPECT_EQ(
        *files,
        std::vector<std::filesystem::path>({
            "a.txt",
            std::filesystem::path("docs") / "guide.txt",
            std::filesystem::path("docs") / "reference" / "api.txt",
            "z.txt",
        })
    );
}

TEST(StatusServiceTest, ExcludesTrackedFilesAndRepositoryMetadata) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );
    write_file(
        repository.work_tree / "tracked.txt",
        std::array{std::byte{'t'}}
    );
    stage_file(repository, "tracked.txt");
    write_file(
        repository.work_tree / "untracked.txt",
        std::array{std::byte{'u'}}
    );
    write_file(
        repository.metadata_dir / "private-note",
        std::array{std::byte{'m'}}
    );

    const auto files = hyper::read_untracked_files(repository);

    ASSERT_TRUE(files.has_value());
    EXPECT_EQ(*files, std::vector<std::filesystem::path>({"untracked.txt"}));
}

TEST(StatusServiceTest, ReturnsEmptyWhenEveryRegularFileIsTracked) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialized_repository(
        temporary_directory.path() / "repository"
    );
    ASSERT_TRUE(std::filesystem::create_directories(
        repository.work_tree / "src"
    ));
    write_file(
        repository.work_tree / "README.md",
        std::array{std::byte{'r'}}
    );
    write_file(
        repository.work_tree / "src" / "main.cpp",
        std::array{std::byte{'m'}}
    );
    stage_file(repository, "README.md");
    stage_file(repository, std::filesystem::path("src") / "main.cpp");

    const auto files = hyper::read_untracked_files(repository);

    ASSERT_TRUE(files.has_value());
    EXPECT_TRUE(files->empty());
}
