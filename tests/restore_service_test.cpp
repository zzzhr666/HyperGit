#include "repository/restore_service.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

#include "index/staging.hpp"
#include "repository/repository.hpp"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() / ("hypergit-restore-service-test-" + std::to_string(unique_suffix));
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

} // namespace

TEST(RestoreServiceTest, RestoresOnlyRequestedIndexEntries) {
    const TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    constexpr std::array first_original{std::byte{'f'}, std::byte{'i'}, std::byte{'r'}, std::byte{'s'}, std::byte{'t'}};
    constexpr std::array second_original{std::byte{'s'}, std::byte{'e'}, std::byte{'c'}, std::byte{'o'}, std::byte{'n'}, std::byte{'d'}};
    write_file(repository.work_tree / "first.txt", first_original);
    write_file(repository.work_tree / "second.txt", second_original);
    stage(repository, "first.txt");
    stage(repository, "second.txt");

    constexpr std::array first_changed{std::byte{'F'}};
    constexpr std::array second_changed{std::byte{'S'}};
    write_file(repository.work_tree / "first.txt", first_changed);
    write_file(repository.work_tree / "second.txt", second_changed);
    const std::array<std::filesystem::path, 1> paths = {"first.txt"};

    ASSERT_TRUE(hyper::restore_paths_from_index(repository, paths));

    EXPECT_EQ(read_file(repository.work_tree / "first.txt"), std::vector<std::byte>(first_original.begin(), first_original.end()));
    EXPECT_EQ(read_file(repository.work_tree / "second.txt"), std::vector<std::byte>(second_changed.begin(), second_changed.end()));
}

TEST(RestoreServiceTest, RejectsMissingRequestedEntryWithoutRestoringAnyFile) {
    const TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    constexpr std::array original{std::byte{'o'}, std::byte{'r'}, std::byte{'i'}, std::byte{'g'}};
    constexpr std::array changed{std::byte{'c'}, std::byte{'h'}, std::byte{'g'}};
    write_file(repository.work_tree / "tracked.txt", original);
    stage(repository, "tracked.txt");
    write_file(repository.work_tree / "tracked.txt", changed);
    const std::array<std::filesystem::path, 2> paths = {
        "tracked.txt",
        "missing.txt",
    };

    EXPECT_FALSE(hyper::restore_paths_from_index(repository, paths));

    EXPECT_EQ(read_file(repository.work_tree / "tracked.txt"), std::vector<std::byte>(changed.begin(), changed.end()));
}

TEST(RestoreServiceTest, FailsWithoutIndexWithoutModifyingWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(temporary_directory.path() / "repository");
    constexpr std::array content{std::byte{'p'}, std::byte{'r'}, std::byte{'e'}};
    write_file(repository.work_tree / "preserved.txt", content);
    const std::array<std::filesystem::path, 1> paths = {"preserved.txt"};

    EXPECT_FALSE(hyper::restore_paths_from_index(repository, paths));

    EXPECT_EQ(read_file(repository.work_tree / "preserved.txt"), std::vector<std::byte>(content.begin(), content.end()));
}
