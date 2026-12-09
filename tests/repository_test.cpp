#include "repository/repository.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-repository-test-" + std::to_string(unique_suffix));
        std::filesystem::create_directories(path_);
    }

    ~TemporaryDirectory() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    [[nodiscard]] const std::filesystem::path& path() const {
        return path_;
    }

private:
    std::filesystem::path path_;
};

std::string read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.is_open());
    return {
        std::istreambuf_iterator<char>{file},
        std::istreambuf_iterator<char>{},
    };
}

} // namespace

TEST(RepositoryTest, CreatesRepositoryAndObjectsDirectories) {
    TemporaryDirectory temporary_directory;

    ASSERT_TRUE(hyper::init_repository(temporary_directory.path()));

    EXPECT_TRUE(std::filesystem::is_directory(
        temporary_directory.path() / hyper::RepositoryDirectoryName
    ));
    EXPECT_TRUE(std::filesystem::is_directory(
        temporary_directory.path() / hyper::RepositoryDirectoryName /
            hyper::ObjectsDirectoryName
    ));
}

TEST(RepositoryTest, CreatesMissingWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "project";

    ASSERT_TRUE(hyper::init_repository(work_tree));

    EXPECT_TRUE(std::filesystem::is_directory(work_tree));
    EXPECT_TRUE(std::filesystem::is_directory(
        work_tree / hyper::RepositoryDirectoryName /
            hyper::ObjectsDirectoryName
    ));
}

TEST(RepositoryTest, CreatesSymbolicHeadForDefaultBranch) {
    TemporaryDirectory temporary_directory;

    ASSERT_TRUE(hyper::init_repository(temporary_directory.path()));

    const auto head_path = temporary_directory.path() /
        hyper::RepositoryDirectoryName / "HEAD";
    EXPECT_TRUE(std::filesystem::is_regular_file(head_path));
    EXPECT_EQ(read_file(head_path), "ref: refs/heads/main\n");
}

TEST(RepositoryTest, IsIdempotent) {
    TemporaryDirectory temporary_directory;

    ASSERT_TRUE(hyper::init_repository(temporary_directory.path()));
    const auto head_path = temporary_directory.path() /
        hyper::RepositoryDirectoryName / "HEAD";
    {
        std::ofstream head(head_path, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(head.is_open());
        head << "ref: refs/heads/feature\n";
        ASSERT_TRUE(head.good());
    }

    ASSERT_TRUE(hyper::init_repository(temporary_directory.path()));

    EXPECT_TRUE(std::filesystem::is_directory(
        temporary_directory.path() / hyper::RepositoryDirectoryName /
            hyper::ObjectsDirectoryName
    ));
    EXPECT_EQ(read_file(head_path), "ref: refs/heads/feature\n");
}

TEST(RepositoryTest, RejectsWorkTreeThatIsAFile) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "work-tree-file";

    std::ofstream file(work_tree);
    ASSERT_TRUE(file.is_open());
    file << "not a directory";
    file.close();

    EXPECT_FALSE(hyper::init_repository(work_tree));
    EXPECT_FALSE(std::filesystem::exists(
        work_tree / hyper::RepositoryDirectoryName
    ));
}

TEST(RepositoryTest, RejectsRepositoryDirectoryThatIsAFile) {
    TemporaryDirectory temporary_directory;
    const auto repository_directory =
        temporary_directory.path() / hyper::RepositoryDirectoryName;

    std::ofstream file(repository_directory);
    ASSERT_TRUE(file.is_open());
    file << "not a directory";
    file.close();

    EXPECT_FALSE(hyper::init_repository(temporary_directory.path()));
    EXPECT_FALSE(std::filesystem::exists(
        repository_directory / hyper::ObjectsDirectoryName
    ));
}

TEST(RepositoryTest, RejectsObjectsDirectoryThatIsAFile) {
    TemporaryDirectory temporary_directory;
    const auto objects_directory =
        temporary_directory.path() / hyper::RepositoryDirectoryName /
            hyper::ObjectsDirectoryName;

    std::filesystem::create_directories(objects_directory.parent_path());
    std::ofstream file(objects_directory);
    ASSERT_TRUE(file.is_open());
    file << "not a directory";
    file.close();

    EXPECT_FALSE(hyper::init_repository(temporary_directory.path()));
}
