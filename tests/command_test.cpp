#include <hypergit/command/command.hpp>

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-command-test-" + std::to_string(unique_suffix));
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

} // namespace

TEST(CommandTest, InitCreatesRepositoryAtExplicitPath) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    const auto repository_path_string = repository_path.string();
    const std::array<std::string_view, 1> args = {repository_path_string};

    EXPECT_EQ(hyper::command::dispatch("init", args), 0);
    EXPECT_TRUE(std::filesystem::is_directory(repository_path / ".hypergit"));
    EXPECT_TRUE(std::filesystem::is_directory(
        repository_path / ".hypergit" / "objects"
    ));
}

TEST(CommandTest, InitCreatesRepositoryInCurrentDirectoryWithoutArguments) {
    TemporaryDirectory temporary_directory;
    CurrentDirectoryGuard current_directory_guard(temporary_directory.path());
    const std::span<const std::string_view> args;

    EXPECT_EQ(hyper::command::dispatch("init", args), 0);
    EXPECT_TRUE(std::filesystem::is_directory(
        temporary_directory.path() / ".hypergit"
    ));
    EXPECT_TRUE(std::filesystem::is_directory(
        temporary_directory.path() / ".hypergit" / "objects"
    ));
}

TEST(CommandTest, InitRejectsMultiplePathsWithoutCreatingRepository) {
    TemporaryDirectory temporary_directory;
    const auto first_path = temporary_directory.path() / "first";
    const auto second_path = temporary_directory.path() / "second";
    const auto first_path_string = first_path.string();
    const auto second_path_string = second_path.string();
    const std::array<std::string_view, 2> args = {
        first_path_string,
        second_path_string
    };

    EXPECT_NE(hyper::command::dispatch("init", args), 0);
    EXPECT_FALSE(std::filesystem::exists(first_path));
    EXPECT_FALSE(std::filesystem::exists(second_path));
}

TEST(CommandTest, InitReportsFailureWhenTargetPathIsAFile) {
    TemporaryDirectory temporary_directory;
    const auto target_path = temporary_directory.path() / "not-a-directory";
    std::ofstream target_file(target_path);
    ASSERT_TRUE(target_file.is_open());
    target_file.close();

    const auto target_path_string = target_path.string();
    const std::array<std::string_view, 1> args = {target_path_string};

    EXPECT_NE(hyper::command::dispatch("init", args), 0);
    EXPECT_TRUE(std::filesystem::is_regular_file(target_path));
    EXPECT_FALSE(std::filesystem::exists(target_path / ".hypergit"));
}
