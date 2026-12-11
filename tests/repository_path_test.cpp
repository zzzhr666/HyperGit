#include "repository/repository.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <string>

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-repository-path-test-" + std::to_string(unique_suffix));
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

hyper::Repository make_repository(const std::filesystem::path& work_tree) {
    return {
        .work_tree = work_tree,
        .metadata_dir = work_tree / hyper::RepositoryDirectoryName,
        .objects_dir = work_tree / hyper::RepositoryDirectoryName /
            hyper::ObjectsDirectoryName,
    };
}

} // namespace

TEST(RepositoryPathTest, ConvertsRelativePathFromNestedWorkingDirectory) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto working_directory = work_tree / "src" / "library";
    ASSERT_TRUE(hyper::init_repository(work_tree));
    ASSERT_TRUE(std::filesystem::create_directories(working_directory));

    const auto result = make_repository(work_tree).to_repo_path(
        working_directory,
        "file.cpp"
    );

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, std::filesystem::path("src") / "library" / "file.cpp");
}

TEST(RepositoryPathTest, ConvertsAbsolutePathInsideWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto target_path = work_tree / "README.md";
    ASSERT_TRUE(hyper::init_repository(work_tree));

    const auto result = make_repository(work_tree).to_repo_path(
        work_tree,
        target_path
    );

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, "README.md");
}

TEST(RepositoryPathTest, NormalizesRelativeParentComponentsInsideWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto working_directory = work_tree / "src" / "library";
    ASSERT_TRUE(hyper::init_repository(work_tree));
    ASSERT_TRUE(std::filesystem::create_directories(working_directory));

    const auto result = make_repository(work_tree).to_repo_path(
        working_directory,
        "../header.hpp"
    );

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, std::filesystem::path("src") / "header.hpp");
}

TEST(RepositoryPathTest, RejectsPathThatEscapesWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto working_directory = work_tree / "src";
    ASSERT_TRUE(hyper::init_repository(work_tree));
    ASSERT_TRUE(std::filesystem::create_directories(working_directory));

    EXPECT_FALSE(make_repository(work_tree).to_repo_path(
        working_directory,
        "../../outside.txt"
    ).has_value());
}

TEST(RepositoryPathTest, RejectsAbsolutePathOutsideWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto outside_path = temporary_directory.path() / "outside.txt";
    ASSERT_TRUE(hyper::init_repository(work_tree));

    EXPECT_FALSE(make_repository(work_tree).to_repo_path(
        work_tree,
        outside_path
    ).has_value());
}

TEST(RepositoryPathTest, RepresentsWorkTreeAsCurrentDirectory) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(work_tree));

    const auto result = make_repository(work_tree).to_repo_path(
        work_tree,
        "."
    );

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, ".");
}

TEST(RepositoryPathTest, ConvertsMissingRelativePathFromNestedWorkingDirectory) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto working_directory = work_tree / "src" / "library";
    ASSERT_TRUE(hyper::init_repository(work_tree));
    ASSERT_TRUE(std::filesystem::create_directories(working_directory));

    const auto result = make_repository(work_tree).to_repo_path(
        working_directory,
        "generated/output.cpp"
    );

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(
        result.value(),
        std::filesystem::path("src") / "library" / "generated" / "output.cpp"
    );
}

TEST(RepositoryPathTest, NormalizesMissingPathParentComponentsInsideWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto working_directory = work_tree / "src" / "library";
    ASSERT_TRUE(hyper::init_repository(work_tree));
    ASSERT_TRUE(std::filesystem::create_directories(working_directory));

    const auto result = make_repository(work_tree).to_repo_path(
        working_directory,
        "../include/generated.hpp"
    );

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(
        result.value(),
        std::filesystem::path("src") / "include" / "generated.hpp"
    );
}

TEST(RepositoryPathTest, RejectsMissingPathOutsideWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto working_directory = work_tree / "src";
    ASSERT_TRUE(hyper::init_repository(work_tree));
    ASSERT_TRUE(std::filesystem::create_directories(working_directory));

    EXPECT_FALSE(make_repository(work_tree).to_repo_path(
        working_directory,
        "../../outside/missing.txt"
    ).has_value());
    EXPECT_FALSE(make_repository(work_tree).to_repo_path(
        working_directory,
        temporary_directory.path() / "outside" / "missing.txt"
    ).has_value());
}
