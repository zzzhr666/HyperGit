#include <hypergit/repository/repository.hpp>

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
            ("hypergit-repository-discovery-test-" +
             std::to_string(unique_suffix));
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

} // namespace

TEST(RepositoryDiscoveryTest, FindsRepositoryAtStartingDirectory) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(work_tree));

    const auto repository = hyper::find_repository(work_tree);

    ASSERT_TRUE(repository.has_value());
    EXPECT_EQ(repository->work_tree, work_tree);
    EXPECT_EQ(repository->metadata_dir,
              work_tree / hyper::RepositoryDirectoryName);
    EXPECT_EQ(repository->objects_dir,
              work_tree / hyper::RepositoryDirectoryName /
                  hyper::ObjectsDirectoryName);
}

TEST(RepositoryDiscoveryTest, FindsNearestRepositoryFromNestedDirectory) {
    TemporaryDirectory temporary_directory;
    const auto outer_work_tree = temporary_directory.path() / "outer";
    const auto inner_work_tree = outer_work_tree / "inner";
    const auto nested_directory = inner_work_tree / "nested" / "directory";

    ASSERT_TRUE(hyper::init_repository(outer_work_tree));
    ASSERT_TRUE(hyper::init_repository(inner_work_tree));
    ASSERT_TRUE(std::filesystem::create_directories(nested_directory));

    const auto repository = hyper::find_repository(nested_directory);

    ASSERT_TRUE(repository.has_value());
    EXPECT_EQ(repository->work_tree, inner_work_tree);
    EXPECT_EQ(repository->metadata_dir,
              inner_work_tree / hyper::RepositoryDirectoryName);
    EXPECT_EQ(repository->objects_dir,
              inner_work_tree / hyper::RepositoryDirectoryName /
                  hyper::ObjectsDirectoryName);
}

TEST(RepositoryDiscoveryTest, ReturnsEmptyWhenNoRepositoryExists) {
    TemporaryDirectory temporary_directory;
    const auto start_path = temporary_directory.path() / "directory";
    ASSERT_TRUE(std::filesystem::create_directories(start_path));

    EXPECT_FALSE(hyper::find_repository(start_path).has_value());
}

TEST(RepositoryDiscoveryTest, ReturnsEmptyWhenStartingDirectoryDoesNotExist) {
    TemporaryDirectory temporary_directory;
    const auto missing_path = temporary_directory.path() / "missing";

    EXPECT_FALSE(hyper::find_repository(missing_path).has_value());
}

TEST(RepositoryDiscoveryTest, ReturnsEmptyWhenMetadataDirectoryIsIncomplete) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "incomplete";
    ASSERT_TRUE(std::filesystem::create_directories(
        work_tree / hyper::RepositoryDirectoryName
    ));

    EXPECT_FALSE(hyper::find_repository(work_tree).has_value());
}

TEST(RepositoryDiscoveryTest, ReturnsEmptyWhenStartingPathIsAFile) {
    TemporaryDirectory temporary_directory;
    const auto file_path = temporary_directory.path() / "file";
    std::ofstream file(file_path);
    ASSERT_TRUE(file.is_open());
    file.close();

    EXPECT_FALSE(hyper::find_repository(file_path).has_value());
}
