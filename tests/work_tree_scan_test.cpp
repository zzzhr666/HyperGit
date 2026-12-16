#include "repository/work_tree_scan.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "repository/ignore_rules.hpp"
#include "repository/repository.hpp"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-work-tree-scan-test-" + std::to_string(unique_suffix));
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
    return repository.value();
}

void write_file(
    const std::filesystem::path& path,
    const std::string_view content = {}
) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    ASSERT_TRUE(file.good());
}

} // namespace

TEST(WorkTreeScanTest, CollectsRegularFilesRecursivelyFromRepositoryRoot) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto repository = initialized_repository(work_tree);
    write_file(work_tree / hyper::IgnoreFileName);
    write_file(work_tree / "README.md");
    write_file(work_tree / "src" / "main.cpp");
    write_file(work_tree / "src" / "library" / "util.cpp");

    const std::array input_paths = {std::filesystem::path{"."}};
    const auto rules = hyper::IgnoreRules::load(work_tree);
    ASSERT_TRUE(rules.has_value());
    const auto paths = hyper::collect_staging_paths(
        repository,
        work_tree,
        input_paths,
        rules
    );

    ASSERT_TRUE(paths.has_value());
    EXPECT_EQ(paths.value(), std::vector<hyper::StagingPath>({
        {.path = hyper::IgnoreFileName, .kind = hyper::StagingPathKind::File},
        {.path = "README.md", .kind = hyper::StagingPathKind::File},
        {.path = "src/library/util.cpp", .kind = hyper::StagingPathKind::File},
        {.path = "src/main.cpp", .kind = hyper::StagingPathKind::File},
    }));
}

TEST(WorkTreeScanTest, ExcludesMetadataAndIgnoredFiles) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto repository = initialized_repository(work_tree);
    write_file(
        work_tree / hyper::IgnoreFileName,
        "*.o\n"
        "build/\n"
    );
    write_file(work_tree / "README.md");
    write_file(work_tree / "object.o");
    write_file(work_tree / "src" / "object.o");
    write_file(work_tree / "build" / "app");
    write_file(work_tree / "src" / "main.cpp");
    write_file(work_tree / ".hypergit" / "internal.txt");

    const std::array input_paths = {std::filesystem::path{"."}};
    const auto rules = hyper::IgnoreRules::load(work_tree);
    ASSERT_TRUE(rules.has_value());
    const auto paths = hyper::collect_staging_paths(
        repository,
        work_tree,
        input_paths,
        rules
    );

    ASSERT_TRUE(paths.has_value());
    EXPECT_EQ(paths.value(), std::vector<hyper::StagingPath>({
        {.path = hyper::IgnoreFileName, .kind = hyper::StagingPathKind::File},
        {.path = "README.md", .kind = hyper::StagingPathKind::File},
        {.path = "src/main.cpp", .kind = hyper::StagingPathKind::File},
    }));
}

TEST(WorkTreeScanTest, ResolvesInputsRelativeToTheCurrentWorkingDirectory) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto repository = initialized_repository(work_tree);
    const auto source_directory = work_tree / "src";
    write_file(work_tree / "README.md");
    write_file(source_directory / "main.cpp");
    write_file(source_directory / "library" / "util.cpp");

    const std::array input_paths = {std::filesystem::path{"."}};
    const auto rules = hyper::IgnoreRules::load(work_tree);
    ASSERT_TRUE(rules.has_value());
    const auto paths = hyper::collect_staging_paths(
        repository,
        source_directory,
        input_paths,
        rules
    );

    ASSERT_TRUE(paths.has_value());
    EXPECT_EQ(paths.value(), std::vector<hyper::StagingPath>({
        {.path = "src/library/util.cpp", .kind = hyper::StagingPathKind::File},
        {.path = "src/main.cpp", .kind = hyper::StagingPathKind::File},
    }));
}

TEST(WorkTreeScanTest, ReturnsSortedUniquePathsForOverlappingInputs) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto repository = initialized_repository(work_tree);
    write_file(work_tree / "src" / "main.cpp");
    write_file(work_tree / "src" / "library" / "util.cpp");

    const std::array input_paths = {
        std::filesystem::path{"src"},
        std::filesystem::path{"src/main.cpp"},
    };
    const auto rules = hyper::IgnoreRules::load(work_tree);
    ASSERT_TRUE(rules.has_value());
    const auto paths = hyper::collect_staging_paths(
        repository,
        work_tree,
        input_paths,
        rules
    );

    ASSERT_TRUE(paths.has_value());
    EXPECT_EQ(paths.value(), std::vector<hyper::StagingPath>({
        {.path = "src/library/util.cpp", .kind = hyper::StagingPathKind::File},
        {.path = "src/main.cpp", .kind = hyper::StagingPathKind::File},
    }));
}

TEST(WorkTreeScanTest, ProducesRemovalForAnExplicitMissingPath) {
    TemporaryDirectory temporary_directory;
    const auto work_tree = temporary_directory.path() / "repository";
    const auto repository = initialized_repository(work_tree);
    const std::array input_paths = {std::filesystem::path{"removed.txt"}};
    const auto rules = hyper::IgnoreRules::load(work_tree);
    ASSERT_TRUE(rules.has_value());

    const auto paths = hyper::collect_staging_paths(
        repository,
        work_tree,
        input_paths,
        rules
    );

    ASSERT_TRUE(paths.has_value());
    EXPECT_EQ(paths.value(), std::vector<hyper::StagingPath>({
        {.path = "removed.txt", .kind = hyper::StagingPathKind::Removal},
    }));
}
