#include "repository/ignore_rules.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-ignore-rules-test-" + std::to_string(unique_suffix));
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

void write_ignore_file(
    const std::filesystem::path& work_tree,
    const std::string_view content
) {
    std::ofstream file(work_tree / hyper::IgnoreFileName, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    ASSERT_TRUE(file.good());
}

} // namespace

TEST(IgnoreRulesTest, MissingIgnoreFileCreatesAnEmptyRuleSet) {
    TemporaryDirectory temporary_directory;

    const auto rules = hyper::IgnoreRules::load(temporary_directory.path());

    ASSERT_TRUE(rules.has_value());
    EXPECT_FALSE(rules.value().ignores("main.cpp", false));
    EXPECT_FALSE(rules.value().ignores("build", true));
    EXPECT_FALSE(rules.value().ignores("build/output.o", false));
}

TEST(IgnoreRulesTest, IgnoresCommentsEmptyLinesAndBasenamePatternsAtAnyDepth) {
    TemporaryDirectory temporary_directory;
    write_ignore_file(
        temporary_directory.path(),
        "# generated files\n"
        "\n"
        "*.o\n"
        "temporary.txt\n"
    );

    const auto rules = hyper::IgnoreRules::load(temporary_directory.path());

    ASSERT_TRUE(rules.has_value());
    EXPECT_TRUE(rules.value().ignores("main.o", false));
    EXPECT_TRUE(rules.value().ignores("src/main.o", false));
    EXPECT_TRUE(rules.value().ignores("temporary.txt", false));
    EXPECT_TRUE(rules.value().ignores("nested/temporary.txt", false));
    EXPECT_FALSE(rules.value().ignores("main.cpp", false));
    EXPECT_FALSE(rules.value().ignores("temporary.txt.bak", false));
}

TEST(IgnoreRulesTest, AppliesDirectoryPatternsToDirectoriesAndTheirDescendants) {
    TemporaryDirectory temporary_directory;
    write_ignore_file(temporary_directory.path(), "build/\n");

    const auto rules = hyper::IgnoreRules::load(temporary_directory.path());

    ASSERT_TRUE(rules.has_value());
    EXPECT_TRUE(rules.value().ignores("build", true));
    EXPECT_FALSE(rules.value().ignores("build", false));
    EXPECT_TRUE(rules.value().ignores("build/app", false));
    EXPECT_TRUE(rules.value().ignores("src/build/app", false));
    EXPECT_FALSE(rules.value().ignores("builder/app", false));
}

TEST(IgnoreRulesTest, AppliesRootAnchoredPatternsOnlyAtRepositoryRoot) {
    TemporaryDirectory temporary_directory;
    write_ignore_file(
        temporary_directory.path(),
        "/output/\n"
        "/src/generated/*\n"
    );

    const auto rules = hyper::IgnoreRules::load(temporary_directory.path());

    ASSERT_TRUE(rules.has_value());
    EXPECT_TRUE(rules.value().ignores("output", true));
    EXPECT_TRUE(rules.value().ignores("output/app", false));
    EXPECT_FALSE(rules.value().ignores("src/output/app", false));
    EXPECT_TRUE(rules.value().ignores("src/generated/code.cpp", false));
    EXPECT_FALSE(rules.value().ignores("generated/code.cpp", false));
}
