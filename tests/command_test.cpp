#include "command/command.hpp"
#include "index/cache.hpp"
#include "index/cache_file.hpp"
#include "object/blob.hpp"
#include "object/commit.hpp"
#include "repository/ignore_rules.hpp"
#include "repository/repository.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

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

void write_text_file(
    const std::filesystem::path& path,
    const std::string_view content
) {
    std::ofstream file(path, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    ASSERT_TRUE(file.good());
}

std::vector<std::byte> read_file(const std::filesystem::path& path) {
    const auto size = std::filesystem::file_size(path);
    std::vector<std::byte> content(size);
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.is_open());
    if (size != 0) {
        file.read(
            reinterpret_cast<char*>(content.data()),
            static_cast<std::streamsize>(content.size())
        );
    }
    EXPECT_TRUE(file.good() || file.eof());
    return content;
}

std::filesystem::path index_path(const std::filesystem::path& work_tree) {
    return work_tree / hyper::RepositoryDirectoryName / hyper::IndexFileName;
}

} // namespace

TEST(CommandTest, InitCreatesRepositoryAtExplicitPath) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    const auto repository_path_string = repository_path.string();
    const std::array<std::string_view, 1> args = {repository_path_string};

    EXPECT_EQ(hyper::command::dispatch("init", args), 0);
    EXPECT_TRUE(std::filesystem::is_directory(
        repository_path / hyper::RepositoryDirectoryName
    ));
    EXPECT_TRUE(std::filesystem::is_directory(
        repository_path / hyper::RepositoryDirectoryName /
            hyper::ObjectsDirectoryName
    ));
}

TEST(CommandTest, InitCreatesRepositoryInCurrentDirectoryWithoutArguments) {
    TemporaryDirectory temporary_directory;
    CurrentDirectoryGuard current_directory_guard(temporary_directory.path());
    const std::span<const std::string_view> args;

    EXPECT_EQ(hyper::command::dispatch("init", args), 0);
    EXPECT_TRUE(std::filesystem::is_directory(
        temporary_directory.path() / hyper::RepositoryDirectoryName
    ));
    EXPECT_TRUE(std::filesystem::is_directory(
        temporary_directory.path() / hyper::RepositoryDirectoryName /
            hyper::ObjectsDirectoryName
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
    EXPECT_FALSE(std::filesystem::exists(
        target_path / hyper::RepositoryDirectoryName
    ));
}

TEST(CommandTest, ConfigWritesUserIdentity) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 3> args = {
        "--user",
        "Ada Lovelace",
        "ada@example.com",
    };
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("config", args), 0);
    EXPECT_TRUE(testing::internal::GetCapturedStdout().empty());

    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    const auto identity = repository->config().read_user_identity();
    ASSERT_TRUE(identity.has_value());
    EXPECT_EQ(identity->name, "Ada Lovelace");
    EXPECT_EQ(identity->email, "ada@example.com");
}

TEST(CommandTest, ConfigRejectsInvalidInvocationWithoutWritingConfig) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto config_path = repository_path / hyper::RepositoryDirectoryName /
        "config";

    {
        CurrentDirectoryGuard current_directory_guard(repository_path);
        constexpr std::array<std::string_view, 1> missing_values = {
            "--user",
        };
        EXPECT_NE(hyper::command::dispatch("config", missing_values), 0);

        constexpr std::array<std::string_view, 3> unsupported_option = {
            "--unknown",
            "Ada Lovelace",
            "ada@example.com",
        };
        EXPECT_NE(hyper::command::dispatch("config", unsupported_option), 0);
        EXPECT_FALSE(std::filesystem::exists(config_path));
    }

    {
        CurrentDirectoryGuard current_directory_guard(temporary_directory.path());
        constexpr std::array<std::string_view, 3> valid_args = {
            "--user",
            "Ada Lovelace",
            "ada@example.com",
        };
        EXPECT_NE(hyper::command::dispatch("config", valid_args), 0);
    }
}

TEST(CommandTest, AddExpandsDirectoriesAndSkipsIgnoredFiles) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    write_text_file(
        repository_path / hyper::IgnoreFileName,
        "*.o\n"
        "build/\n"
    );
    write_text_file(repository_path / "README.md", "readme");
    write_text_file(repository_path / "object.o", "object");
    ASSERT_TRUE(std::filesystem::create_directories(repository_path / "build"));
    write_text_file(repository_path / "build" / "app", "app");
    ASSERT_TRUE(std::filesystem::create_directories(repository_path / "src"));
    write_text_file(repository_path / "src" / "main.cpp", "main");

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> add_args = {"."};
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);

    const auto index = hyper::cache::read_cache_file(index_path(repository_path));
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 3U);
    EXPECT_EQ(index->entries.at(0).path, hyper::IgnoreFileName);
    EXPECT_EQ(index->entries.at(1).path, "README.md");
    EXPECT_EQ(index->entries.at(2).path, std::filesystem::path("src") / "main.cpp");
}

TEST(CommandTest, AddWarnsAndContinuesWhenIgnoreRulesCannotBeLoaded) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    ASSERT_TRUE(std::filesystem::create_directory(repository_path / hyper::IgnoreFileName));
    write_text_file(repository_path / "object.o", "object");

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> add_args = {"."};
    testing::internal::CaptureStderr();
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
    EXPECT_EQ(
        testing::internal::GetCapturedStderr(),
        "warning: could not load .gitignore.hyper; no user ignore rules will be applied\n"
    );

    const auto index = hyper::cache::read_cache_file(index_path(repository_path));
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 1U);
    EXPECT_EQ(index->entries.front().path, "object.o");
}

TEST(CommandTest, AddStagesAllFilesAndWritesOneSortedIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    ASSERT_TRUE(std::filesystem::create_directory(repository_path / "src"));

    const std::array readme_content{
        std::byte{'H'},
        std::byte{'i'},
        std::byte{'\n'},
    };
    const std::array binary_content{
        std::byte{0x00},
        std::byte{0x7F},
        std::byte{0xFF},
    };
    write_file(repository_path / "README.md", readme_content);
    write_file(repository_path / "src" / "data.bin", binary_content);

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 2> args = {
        "src/data.bin",
        "README.md",
    };
    ASSERT_EQ(hyper::command::dispatch("add", args), 0);

    const auto index = hyper::cache::read_cache_file(index_path(repository_path));
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 2U);
    EXPECT_EQ(index->entries[0].path, "README.md");
    EXPECT_EQ(
        index->entries[1].path,
        std::filesystem::path("src") / "data.bin"
    );

    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    auto readme_digest = index->entries[0].obj_id;
    auto binary_digest = index->entries[1].obj_id;
    const auto readme_id = hyper::ObjectId::from_digest(readme_digest);
    const auto binary_id = hyper::ObjectId::from_digest(binary_digest);
    ASSERT_TRUE(readme_id.has_value());
    ASSERT_TRUE(binary_id.has_value());
    EXPECT_EQ(
        hyper::read_blob(repository->objects(), *readme_id),
        std::optional<std::vector<std::byte>>(
            std::vector<std::byte>(readme_content.begin(), readme_content.end())
        )
    );
    EXPECT_EQ(
        hyper::read_blob(repository->objects(), *binary_id),
        std::optional<std::vector<std::byte>>(
            std::vector<std::byte>(binary_content.begin(), binary_content.end())
        )
    );
}

TEST(CommandTest, AddFromSubdirectoryStoresRepositoryRelativePath) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto source_directory = repository_path / "src";
    ASSERT_TRUE(std::filesystem::create_directory(source_directory));
    write_file(source_directory / "main.cpp", std::array{std::byte{'x'}});

    CurrentDirectoryGuard current_directory_guard(source_directory);
    constexpr std::array<std::string_view, 1> args = {"main.cpp"};
    ASSERT_EQ(hyper::command::dispatch("add", args), 0);

    const auto index = hyper::cache::read_cache_file(index_path(repository_path));
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 1U);
    EXPECT_EQ(
        index->entries.front().path,
        std::filesystem::path("src") / "main.cpp"
    );
}

TEST(CommandTest, AddRejectsEmptyArgumentListWithoutCreatingIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));

    CurrentDirectoryGuard current_directory_guard(repository_path);
    const std::span<const std::string_view> args;
    EXPECT_NE(hyper::command::dispatch("add", args), 0);
    EXPECT_FALSE(std::filesystem::exists(index_path(repository_path)));
}

TEST(CommandTest, AddRejectsInvocationOutsideRepository) {
    TemporaryDirectory temporary_directory;
    write_file(temporary_directory.path() / "file.txt", std::array{std::byte{'x'}});

    CurrentDirectoryGuard current_directory_guard(temporary_directory.path());
    constexpr std::array<std::string_view, 1> args = {"file.txt"};
    EXPECT_NE(hyper::command::dispatch("add", args), 0);
}

TEST(CommandTest, AddDoesNotPublishPartialIndexWhenAPathEscapesTheRepository) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    write_file(repository_path / "already-staged.txt", std::array{std::byte{'a'}});
    write_file(repository_path / "new-file.txt", std::array{std::byte{'b'}});

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> initial_args = {
        "already-staged.txt",
    };
    ASSERT_EQ(hyper::command::dispatch("add", initial_args), 0);

    constexpr std::array<std::string_view, 2> failing_args = {
        "new-file.txt",
        "../outside.txt",
    };
    EXPECT_NE(hyper::command::dispatch("add", failing_args), 0);

    const auto index = hyper::cache::read_cache_file(index_path(repository_path));
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 1U);
    EXPECT_EQ(index->entries.front().path, "already-staged.txt");
}

TEST(CommandTest, AddRemovesDeletedPathFromIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    write_file(repository_path / "deleted.txt", std::array{std::byte{'d'}});
    write_file(repository_path / "kept.txt", std::array{std::byte{'k'}});

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 2> initial_args = {
        "deleted.txt",
        "kept.txt",
    };
    ASSERT_EQ(hyper::command::dispatch("add", initial_args), 0);
    ASSERT_TRUE(std::filesystem::remove(repository_path / "deleted.txt"));

    constexpr std::array<std::string_view, 1> deleted_path = {
        "deleted.txt",
    };
    ASSERT_EQ(hyper::command::dispatch("add", deleted_path), 0);

    const auto index = hyper::cache::read_cache_file(index_path(repository_path));
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 1U);
    EXPECT_EQ(index->entries.front().path, "kept.txt");
}

TEST(CommandTest, AddTreatsMissingUntrackedPathAsSuccessfulNoOp) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> missing_path = {
        "never-tracked.txt",
    };
    EXPECT_EQ(hyper::command::dispatch("add", missing_path), 0);
    EXPECT_FALSE(std::filesystem::exists(index_path(repository_path)));
}

TEST(CommandTest, AddSkipsMissingPathInsideRepositoryMetadata) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    write_file(repository_path / "tracked.txt", std::array{std::byte{'t'}});

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> initial_args = {"tracked.txt"};
    ASSERT_EQ(hyper::command::dispatch("add", initial_args), 0);

    constexpr std::array<std::string_view, 1> metadata_path = {
        ".hypergit/missing.txt",
    };
    EXPECT_EQ(hyper::command::dispatch("add", metadata_path), 0);

    const auto index = hyper::cache::read_cache_file(index_path(repository_path));
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 1U);
    EXPECT_EQ(index->entries.front().path, "tracked.txt");
}

TEST(CommandTest, AddPublishesFileAndDeletionInOneIndexUpdate) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    write_file(repository_path / "old.txt", std::array{std::byte{'o'}});

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> initial_args = {"old.txt"};
    ASSERT_EQ(hyper::command::dispatch("add", initial_args), 0);
    ASSERT_TRUE(std::filesystem::remove(repository_path / "old.txt"));
    write_file(repository_path / "new.txt", std::array{std::byte{'n'}});

    constexpr std::array<std::string_view, 2> changed_args = {
        "new.txt",
        "old.txt",
    };
    ASSERT_EQ(hyper::command::dispatch("add", changed_args), 0);

    const auto index = hyper::cache::read_cache_file(index_path(repository_path));
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 1U);
    EXPECT_EQ(index->entries.front().path, "new.txt");
}

TEST(CommandTest, CommitUsesConfiguredIdentityAndPrintsNewCommitId) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    ASSERT_TRUE(repository->config().write_user_identity({
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    }));
    write_file(repository_path / "README.md", std::array{std::byte{'x'}});

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> add_args = {"README.md"};
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);

    constexpr std::array<std::string_view, 2> commit_args = {
        "-m",
        "Initial snapshot\n",
    };
    const auto earliest_timestamp = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()
    ).count();
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", commit_args), 0);
    const auto output = testing::internal::GetCapturedStdout();
    const auto latest_timestamp = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()
    ).count();

    ASSERT_EQ(output.size(), 65U);
    ASSERT_EQ(output.back(), '\n');
    const auto commit_id = hyper::ObjectId::from_hex(
        std::string_view(output).substr(0, output.size() - 1)
    );
    ASSERT_TRUE(commit_id.has_value());

    const auto commit = hyper::read_commit(repository->objects(), *commit_id);
    ASSERT_TRUE(commit.has_value());
    EXPECT_EQ(commit->message, "Initial snapshot\n");
    EXPECT_EQ(commit->author.name, "Ada Lovelace");
    EXPECT_EQ(commit->author.email, "ada@example.com");
    EXPECT_EQ(commit->committer.name, commit->author.name);
    EXPECT_EQ(commit->committer.email, commit->author.email);
    EXPECT_EQ(commit->committer.timestamp, commit->author.timestamp);
    EXPECT_EQ(
        commit->committer.utc_offset_minutes,
        commit->author.utc_offset_minutes
    );
    EXPECT_EQ(commit->author.utc_offset_minutes, 0);
    EXPECT_GE(commit->author.timestamp, earliest_timestamp);
    EXPECT_LE(commit->author.timestamp, latest_timestamp);

    const auto head_reference = repository->references().read_head();
    ASSERT_TRUE(head_reference.has_value());
    const auto current = repository->references().read(*head_reference);
    ASSERT_TRUE(current.has_value());
    EXPECT_EQ(current->object_id, std::optional<hyper::ObjectId>{*commit_id});
}

TEST(CommandTest, CommitRejectsInvalidArgumentsAndMissingIdentity) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    write_file(repository_path / "README.md", std::array{std::byte{'x'}});

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> add_args = {"README.md"};
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);

    constexpr std::array<std::string_view, 1> missing_message = {"-m"};
    EXPECT_NE(hyper::command::dispatch("commit", missing_message), 0);

    constexpr std::array<std::string_view, 2> unsupported_option = {
        "--message",
        "message",
    };
    EXPECT_NE(hyper::command::dispatch("commit", unsupported_option), 0);

    constexpr std::array<std::string_view, 2> commit_args = {
        "-m",
        "message",
    };
    EXPECT_NE(hyper::command::dispatch("commit", commit_args), 0);

    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    const auto head_reference = repository->references().read_head();
    ASSERT_TRUE(head_reference.has_value());
    const auto current = repository->references().read(*head_reference);
    ASSERT_TRUE(current.has_value());
    EXPECT_FALSE(current->object_id.has_value());
}

TEST(CommandTest, LogPrintsLinearHistoryNewestFirst) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    ASSERT_TRUE(repository->config().write_user_identity({
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    }));
    write_file(repository_path / "README.md", std::array{std::byte{'1'}});

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> add_args = {"README.md"};
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);

    constexpr std::array<std::string_view, 2> first_commit_args = {
        "-m",
        "first snapshot",
    };
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", first_commit_args), 0);
    const auto first_commit_output = testing::internal::GetCapturedStdout();
    ASSERT_EQ(first_commit_output.size(), 65U);
    const auto first_id = first_commit_output.substr(
        0,
        first_commit_output.size() - 1
    );

    write_file(repository_path / "README.md", std::array{std::byte{'2'}});
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);

    constexpr std::array<std::string_view, 2> second_commit_args = {
        "-m",
        "second snapshot",
    };
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", second_commit_args), 0);
    const auto second_commit_output = testing::internal::GetCapturedStdout();
    ASSERT_EQ(second_commit_output.size(), 65U);
    const auto second_id = second_commit_output.substr(
        0,
        second_commit_output.size() - 1
    );

    const std::span<const std::string_view> log_args;
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("log", log_args), 0);
    const auto output = testing::internal::GetCapturedStdout();

    const auto second_position = output.find("commit " + second_id);
    const auto first_position = output.find("commit " + first_id);
    ASSERT_NE(second_position, std::string::npos);
    ASSERT_NE(first_position, std::string::npos);
    EXPECT_LT(second_position, first_position);
    EXPECT_NE(output.find("Author: Ada Lovelace <ada@example.com>"), std::string::npos);
    EXPECT_NE(output.find("first snapshot"), std::string::npos);
    EXPECT_NE(output.find("second snapshot"), std::string::npos);
}

TEST(CommandTest, LogPrintsNothingForUnbornHeadAndRejectsInvalidInvocation) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));

    {
        CurrentDirectoryGuard current_directory_guard(repository_path);
        const std::span<const std::string_view> no_args;
        testing::internal::CaptureStdout();
        EXPECT_EQ(hyper::command::dispatch("log", no_args), 0);
        EXPECT_TRUE(testing::internal::GetCapturedStdout().empty());

        constexpr std::array<std::string_view, 1> unexpected_args = {
            "unexpected",
        };
        EXPECT_NE(hyper::command::dispatch("log", unexpected_args), 0);
    }

    {
        CurrentDirectoryGuard current_directory_guard(temporary_directory.path());
        const std::span<const std::string_view> no_args;
        EXPECT_NE(hyper::command::dispatch("log", no_args), 0);
    }
}

TEST(CommandTest, StatusPrintsCleanMessageForCleanWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));

    CurrentDirectoryGuard current_directory_guard(repository_path);
    const std::span<const std::string_view> args;
    testing::internal::CaptureStdout();
    EXPECT_EQ(hyper::command::dispatch("status", args), 0);
    EXPECT_EQ(testing::internal::GetCapturedStdout(), "working tree clean\n");
}

TEST(CommandTest, StatusPrintsUntrackedFilesForOtherwiseCleanWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    ASSERT_TRUE(std::filesystem::create_directories(repository_path / "docs"));
    write_file(
        repository_path / "z-untracked.txt",
        std::array{std::byte{'z'}}
    );
    write_file(
        repository_path / "a-untracked.txt",
        std::array{std::byte{'a'}}
    );
    write_file(
        repository_path / "docs" / "guide.txt",
        std::array{std::byte{'g'}}
    );

    CurrentDirectoryGuard current_directory_guard(repository_path);
    const std::span<const std::string_view> args;
    testing::internal::CaptureStdout();
    EXPECT_EQ(hyper::command::dispatch("status", args), 0);
    EXPECT_EQ(
        testing::internal::GetCapturedStdout(),
        "Untracked files:\n"
        "a-untracked.txt\n"
        "docs/guide.txt\n"
        "z-untracked.txt\n"
    );
}

TEST(CommandTest, StatusPrintsStagedAndUnstagedChangesInPathOrder) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    write_file(repository_path / "deleted.txt", std::array{std::byte{'d'}});
    write_file(repository_path / "modified.txt", std::array{std::byte{'m'}});

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 2> add_args = {
        "modified.txt",
        "deleted.txt",
    };
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
    ASSERT_TRUE(std::filesystem::remove(repository_path / "deleted.txt"));
    write_file(repository_path / "modified.txt", std::array{std::byte{'x'}});
    write_file(
        repository_path / "z-untracked.txt",
        std::array{std::byte{'z'}}
    );
    write_file(
        repository_path / "a-untracked.txt",
        std::array{std::byte{'a'}}
    );

    const std::span<const std::string_view> status_args;
    testing::internal::CaptureStdout();
    EXPECT_EQ(hyper::command::dispatch("status", status_args), 0);
    EXPECT_EQ(
        testing::internal::GetCapturedStdout(),
        "Changes staged for commit:\n"
        "added: deleted.txt\n"
        "added: modified.txt\n"
        "\n"
        "Changes not staged for commit:\n"
        "deleted: deleted.txt\n"
        "modified: modified.txt\n"
        "\n"
        "Untracked files:\n"
        "a-untracked.txt\n"
        "z-untracked.txt\n"
    );
}

TEST(CommandTest, StatusRejectsArgumentsAndInvocationOutsideRepository) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));

    {
        CurrentDirectoryGuard current_directory_guard(repository_path);
        constexpr std::array<std::string_view, 1> args = {"unexpected"};
        EXPECT_NE(hyper::command::dispatch("status", args), 0);
    }

    {
        CurrentDirectoryGuard current_directory_guard(temporary_directory.path());
        const std::span<const std::string_view> args;
        EXPECT_NE(hyper::command::dispatch("status", args), 0);
    }
}

TEST(CommandTest, RestoreUsesPathRelativeToCurrentWorkingDirectory) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    const auto source_directory = repository_path / "src";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    ASSERT_TRUE(std::filesystem::create_directory(source_directory));
    constexpr std::array original = {
        std::byte{'o'},
        std::byte{'r'},
        std::byte{'i'},
        std::byte{'g'},
        std::byte{'i'},
        std::byte{'n'},
        std::byte{'a'},
        std::byte{'l'},
    };
    constexpr std::array changed = {
        std::byte{'c'},
        std::byte{'h'},
        std::byte{'a'},
        std::byte{'n'},
        std::byte{'g'},
        std::byte{'e'},
        std::byte{'d'},
    };
    write_file(source_directory / "main.cpp", original);

    {
        CurrentDirectoryGuard current_directory_guard(repository_path);
        constexpr std::array<std::string_view, 1> add_args = {"src/main.cpp"};
        ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
    }

    write_file(source_directory / "main.cpp", changed);

    CurrentDirectoryGuard current_directory_guard(source_directory);
    constexpr std::array<std::string_view, 1> restore_args = {"main.cpp"};
    EXPECT_EQ(hyper::command::dispatch("restore", restore_args), 0);
    EXPECT_EQ(
        read_file(source_directory / "main.cpp"),
        std::vector<std::byte>(original.begin(), original.end())
    );
}

TEST(CommandTest, RestoreRejectsInvalidInvocationWithoutModifyingFile) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    constexpr std::array original = {
        std::byte{'o'},
        std::byte{'r'},
        std::byte{'i'},
        std::byte{'g'},
    };
    constexpr std::array changed = {
        std::byte{'c'},
        std::byte{'h'},
        std::byte{'g'},
    };
    write_file(repository_path / "tracked.txt", original);

    {
        CurrentDirectoryGuard current_directory_guard(repository_path);
        constexpr std::array<std::string_view, 1> add_args = {"tracked.txt"};
        ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
    }

    write_file(repository_path / "tracked.txt", changed);

    {
        CurrentDirectoryGuard current_directory_guard(repository_path);
        const std::span<const std::string_view> no_args;
        EXPECT_NE(hyper::command::dispatch("restore", no_args), 0);
        EXPECT_EQ(
            read_file(repository_path / "tracked.txt"),
            std::vector<std::byte>(changed.begin(), changed.end())
        );
    }

    {
        CurrentDirectoryGuard current_directory_guard(temporary_directory.path());
        constexpr std::array<std::string_view, 1> restore_args = {"repository/tracked.txt"};
        EXPECT_NE(hyper::command::dispatch("restore", restore_args), 0);
        EXPECT_EQ(
            read_file(repository_path / "tracked.txt"),
            std::vector<std::byte>(changed.begin(), changed.end())
        );
    }
}

TEST(CommandTest, RestoreStagedSelectivelyRestoresIndexFromHeadWithoutChangingWorkTree) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    ASSERT_TRUE(repository->config().write_user_identity({
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    }));
    constexpr std::array committed = {
        std::byte{'b'},
        std::byte{'a'},
        std::byte{'s'},
        std::byte{'e'},
    };
    constexpr std::array staged = {
        std::byte{'s'},
        std::byte{'t'},
        std::byte{'a'},
        std::byte{'g'},
        std::byte{'e'},
        std::byte{'d'},
    };
    constexpr std::array work_tree = {
        std::byte{'w'},
        std::byte{'o'},
        std::byte{'r'},
        std::byte{'k'},
    };
    write_file(repository_path / "tracked.txt", committed);

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> add_args = {"tracked.txt"};
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
    constexpr std::array<std::string_view, 2> commit_args = {
        "-m",
        "initial",
    };
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", commit_args), 0);
    testing::internal::GetCapturedStdout();

    write_file(repository_path / "tracked.txt", staged);
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
    write_file(repository_path / "tracked.txt", work_tree);

    const auto staged_index = hyper::cache::read_cache_file(index_path(repository_path));
    ASSERT_TRUE(staged_index.has_value());
    ASSERT_EQ(staged_index->entries.size(), 1U);
    const auto staged_object_id = staged_index->entries.front().obj_id;
    constexpr std::array<std::string_view, 1> missing_path_args = {"--staged"};
    EXPECT_NE(hyper::command::dispatch("restore", missing_path_args), 0);

    const auto preserved_index = hyper::cache::read_cache_file(index_path(repository_path));
    ASSERT_TRUE(preserved_index.has_value());
    ASSERT_EQ(preserved_index->entries.size(), 1U);
    EXPECT_EQ(preserved_index->entries.front().obj_id, staged_object_id);

    constexpr std::array<std::string_view, 2> restore_args = {
        "--staged",
        "tracked.txt",
    };
    ASSERT_EQ(hyper::command::dispatch("restore", restore_args), 0);

    const auto index = hyper::cache::read_cache_file(index_path(repository_path));
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 1U);
    const auto object_id = hyper::ObjectId::from_digest(index->entries.front().obj_id);
    ASSERT_TRUE(object_id.has_value());
    EXPECT_EQ(
        hyper::read_blob(repository->objects(), object_id.value()),
        std::optional<std::vector<std::byte>>(
            std::vector<std::byte>(committed.begin(), committed.end())
        )
    );
    EXPECT_EQ(
        read_file(repository_path / "tracked.txt"),
        std::vector<std::byte>(work_tree.begin(), work_tree.end())
    );
}

TEST(CommandTest, BranchCreatesReferenceAtCurrentHeadWithoutChangingHead) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    ASSERT_TRUE(repository->config().write_user_identity({
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    }));
    write_file(repository_path / "tracked.txt", std::array{std::byte{'x'}});

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> add_args = {"tracked.txt"};
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
    constexpr std::array<std::string_view, 2> commit_args = {
        "-m",
        "initial",
    };
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", commit_args), 0);
    testing::internal::GetCapturedStdout();

    constexpr std::array<std::string_view, 1> branch_args = {"feature"};
    ASSERT_EQ(hyper::command::dispatch("branch", branch_args), 0);

    const auto head_path = repository->references().read_head();
    ASSERT_TRUE(head_path.has_value());
    EXPECT_EQ(head_path.value(), std::filesystem::path("refs/heads/main"));
    const auto head = repository->references().read(head_path.value());
    ASSERT_TRUE(head.has_value());
    ASSERT_TRUE(head->object_id.has_value());
    const auto branch = repository->references().read("refs/heads/feature");
    ASSERT_TRUE(branch.has_value());
    EXPECT_EQ(branch->object_id, head->object_id);
}

TEST(CommandTest, BranchListsLocalBranchesAndMarksTheCurrentBranch) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    const auto main_id = hyper::ObjectId::from_hex(
        "11111111111111111111111111111111"
        "11111111111111111111111111111111"
    );
    const auto feature_id = hyper::ObjectId::from_hex(
        "22222222222222222222222222222222"
        "22222222222222222222222222222222"
    );
    ASSERT_TRUE(main_id.has_value());
    ASSERT_TRUE(feature_id.has_value());
    ASSERT_TRUE(repository.value().references().update("refs/heads/main", main_id.value()));
    ASSERT_TRUE(repository.value().references().update("refs/heads/feature", feature_id.value()));

    CurrentDirectoryGuard current_directory_guard(repository_path);
    const std::span<const std::string_view> list_args;
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("branch", list_args), 0);
    EXPECT_EQ(testing::internal::GetCapturedStdout(), "   feature\n-> main\n");

    ASSERT_TRUE(repository.value().references().write_head("refs/heads/feature"));
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("branch", list_args), 0);
    EXPECT_EQ(testing::internal::GetCapturedStdout(), "-> feature\n   main\n");
}

TEST(CommandTest, BranchRejectsMoreThanOneBranchName) {
    constexpr std::array<std::string_view, 2> branch_args = {
        "feature",
        "topic",
    };

    testing::internal::CaptureStderr();
    EXPECT_NE(hyper::command::dispatch("branch", branch_args), 0);
    EXPECT_EQ(
        testing::internal::GetCapturedStderr(),
        "error: 'branch' accepts at most one branch name\n"
        "usage: hyperGit branch [<name>]\n"
    );
}

TEST(CommandTest, BranchRejectsDuplicateUnbornHeadAndInvalidNameWithoutWritingReference) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());

    {
        CurrentDirectoryGuard current_directory_guard(repository_path);
        constexpr std::array<std::string_view, 1> branch_args = {"feature"};
        EXPECT_NE(hyper::command::dispatch("branch", branch_args), 0);
        EXPECT_FALSE(std::filesystem::exists(
            repository->metadata_dir / "refs" / "heads" / "feature"
        ));

        constexpr std::array<std::string_view, 1> invalid_args = {"../invalid"};
        EXPECT_NE(hyper::command::dispatch("branch", invalid_args), 0);
        EXPECT_FALSE(std::filesystem::exists(
            repository->metadata_dir / "refs" / "invalid"
        ));
    }

    ASSERT_TRUE(repository->config().write_user_identity({
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    }));
    write_file(repository_path / "tracked.txt", std::array{std::byte{'x'}});

    {
        CurrentDirectoryGuard current_directory_guard(repository_path);
        constexpr std::array<std::string_view, 1> add_args = {"tracked.txt"};
        ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
        constexpr std::array<std::string_view, 2> commit_args = {
            "-m",
            "initial",
        };
        testing::internal::CaptureStdout();
        ASSERT_EQ(hyper::command::dispatch("commit", commit_args), 0);
        testing::internal::GetCapturedStdout();

        constexpr std::array<std::string_view, 1> branch_args = {"feature"};
        ASSERT_EQ(hyper::command::dispatch("branch", branch_args), 0);
        const auto original_branch = repository->references().read("refs/heads/feature");
        ASSERT_TRUE(original_branch.has_value());
        ASSERT_TRUE(original_branch->object_id.has_value());

        write_file(repository_path / "tracked.txt", std::array{std::byte{'y'}});
        ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
        testing::internal::CaptureStdout();
        ASSERT_EQ(hyper::command::dispatch("commit", commit_args), 0);
        testing::internal::GetCapturedStdout();

        EXPECT_NE(hyper::command::dispatch("branch", branch_args), 0);
        const auto branch_after_duplicate = repository->references().read("refs/heads/feature");
        ASSERT_TRUE(branch_after_duplicate.has_value());
        EXPECT_EQ(branch_after_duplicate->object_id, original_branch->object_id);
    }
}

TEST(CommandTest, SwitchChangesHeadAndRestoresTheTargetBranchSnapshot) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    ASSERT_TRUE(repository->config().write_user_identity({
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    }));
    constexpr std::array feature_content = {
        std::byte{'f'},
        std::byte{'e'},
        std::byte{'a'},
        std::byte{'t'},
        std::byte{'u'},
        std::byte{'r'},
        std::byte{'e'},
    };
    constexpr std::array main_content = {
        std::byte{'m'},
        std::byte{'a'},
        std::byte{'i'},
        std::byte{'n'},
    };
    write_file(repository_path / "tracked.txt", feature_content);

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> add_args = {"tracked.txt"};
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
    constexpr std::array<std::string_view, 2> commit_args = {
        "-m",
        "initial",
    };
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", commit_args), 0);
    testing::internal::GetCapturedStdout();

    constexpr std::array<std::string_view, 1> branch_args = {"feature"};
    ASSERT_EQ(hyper::command::dispatch("branch", branch_args), 0);

    write_file(repository_path / "tracked.txt", main_content);
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", commit_args), 0);
    testing::internal::GetCapturedStdout();

    constexpr std::array<std::string_view, 1> switch_args = {"feature"};
    ASSERT_EQ(hyper::command::dispatch("switch", switch_args), 0);

    const auto head_path = repository->references().read_head();
    ASSERT_TRUE(head_path.has_value());
    EXPECT_EQ(head_path.value(), std::filesystem::path("refs/heads/feature"));
    EXPECT_EQ(
        read_file(repository_path / "tracked.txt"),
        std::vector<std::byte>(feature_content.begin(), feature_content.end())
    );
}

TEST(CommandTest, SwitchRejectsInvalidArgumentsMissingBranchAndInvocationOutsideRepository) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));

    {
        CurrentDirectoryGuard current_directory_guard(repository_path);
        const std::span<const std::string_view> no_args;
        EXPECT_NE(hyper::command::dispatch("switch", no_args), 0);

        constexpr std::array<std::string_view, 2> too_many_args = {
            "first",
            "second",
        };
        EXPECT_NE(hyper::command::dispatch("switch", too_many_args), 0);

        constexpr std::array<std::string_view, 1> missing_branch_args = {
            "missing",
        };
        EXPECT_NE(hyper::command::dispatch("switch", missing_branch_args), 0);

        const auto repository = hyper::find_repository(repository_path);
        ASSERT_TRUE(repository.has_value());
        const auto head_path = repository->references().read_head();
        ASSERT_TRUE(head_path.has_value());
        EXPECT_EQ(head_path.value(), std::filesystem::path("refs/heads/main"));
    }

    {
        CurrentDirectoryGuard current_directory_guard(temporary_directory.path());
        constexpr std::array<std::string_view, 1> switch_args = {"main"};
        EXPECT_NE(hyper::command::dispatch("switch", switch_args), 0);
    }
}

TEST(CommandTest, SwitchCreateOptionCreatesBranchAtCurrentHeadAndPreservesWorkingTreeChanges) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    ASSERT_TRUE(repository->config().write_user_identity({
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    }));
    constexpr std::array committed_content = {
        std::byte{'b'},
        std::byte{'a'},
        std::byte{'s'},
        std::byte{'e'},
    };
    constexpr std::array local_content = {
        std::byte{'l'},
        std::byte{'o'},
        std::byte{'c'},
        std::byte{'a'},
        std::byte{'l'},
    };
    write_file(repository_path / "tracked.txt", committed_content);

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> add_args = {"tracked.txt"};
    ASSERT_EQ(hyper::command::dispatch("add", add_args), 0);
    constexpr std::array<std::string_view, 2> commit_args = {
        "-m",
        "initial",
    };
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", commit_args), 0);
    testing::internal::GetCapturedStdout();

    const auto main_head = repository->references().read("refs/heads/main");
    ASSERT_TRUE(main_head.has_value());
    ASSERT_TRUE(main_head->object_id.has_value());
    write_file(repository_path / "tracked.txt", local_content);

    constexpr std::array<std::string_view, 2> switch_args = {
        "-c",
        "feature",
    };
    ASSERT_EQ(hyper::command::dispatch("switch", switch_args), 0);

    const auto head_path = repository->references().read_head();
    ASSERT_TRUE(head_path.has_value());
    EXPECT_EQ(head_path.value(), std::filesystem::path("refs/heads/feature"));
    const auto feature_head = repository->references().read("refs/heads/feature");
    ASSERT_TRUE(feature_head.has_value());
    EXPECT_EQ(feature_head->object_id, main_head->object_id);
    EXPECT_EQ(
        read_file(repository_path / "tracked.txt"),
        std::vector<std::byte>(local_content.begin(), local_content.end())
    );
}

TEST(CommandTest, SwitchCreateOptionCreatesAndSwitchesToUnbornBranch) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 2> switch_args = {
        "-c",
        "feature",
    };
    ASSERT_EQ(hyper::command::dispatch("switch", switch_args), 0);

    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    const auto head_path = repository->references().read_head();
    ASSERT_TRUE(head_path.has_value());
    EXPECT_EQ(head_path.value(), std::filesystem::path("refs/heads/feature"));
    EXPECT_FALSE(std::filesystem::exists(
        repository->metadata_dir / "refs" / "heads" / "feature"
    ));
}

TEST(CommandTest, MergeFastForwardsAndReportsSuccess) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    ASSERT_TRUE(repository->config().write_user_identity({
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    }));
    write_file(repository_path / "shared.txt", std::array{std::byte{'s'}});

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> add_shared = {"shared.txt"};
    constexpr std::array<std::string_view, 2> initial_commit = {"-m", "initial"};
    ASSERT_EQ(hyper::command::dispatch("add", add_shared), 0);
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", initial_commit), 0);
    testing::internal::GetCapturedStdout();

    constexpr std::array<std::string_view, 1> feature_branch = {"feature"};
    ASSERT_EQ(hyper::command::dispatch("branch", feature_branch), 0);
    ASSERT_EQ(hyper::command::dispatch("switch", feature_branch), 0);
    write_file(repository_path / "feature.txt", std::array{std::byte{'f'}});
    constexpr std::array<std::string_view, 1> add_feature = {"feature.txt"};
    constexpr std::array<std::string_view, 2> feature_commit = {"-m", "feature"};
    ASSERT_EQ(hyper::command::dispatch("add", add_feature), 0);
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", feature_commit), 0);
    testing::internal::GetCapturedStdout();

    constexpr std::array<std::string_view, 1> main_branch = {"main"};
    ASSERT_EQ(hyper::command::dispatch("switch", main_branch), 0);
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("merge", feature_branch), 0);
    EXPECT_EQ(testing::internal::GetCapturedStdout(), "Fast-forwarded to branch 'feature'.\n");
    EXPECT_TRUE(std::filesystem::exists(repository_path / "feature.txt"));
}

TEST(CommandTest, MergePreparesThreeWayMergeAndExplainsHowToFinishIt) {
    TemporaryDirectory temporary_directory;
    const auto repository_path = temporary_directory.path() / "repository";
    ASSERT_TRUE(hyper::init_repository(repository_path));
    const auto repository = hyper::find_repository(repository_path);
    ASSERT_TRUE(repository.has_value());
    ASSERT_TRUE(repository->config().write_user_identity({
        .name = "Ada Lovelace",
        .email = "ada@example.com",
    }));
    write_file(repository_path / "shared.txt", std::array{std::byte{'s'}});

    CurrentDirectoryGuard current_directory_guard(repository_path);
    constexpr std::array<std::string_view, 1> add_shared = {"shared.txt"};
    constexpr std::array<std::string_view, 2> initial_commit = {"-m", "initial"};
    ASSERT_EQ(hyper::command::dispatch("add", add_shared), 0);
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", initial_commit), 0);
    testing::internal::GetCapturedStdout();

    constexpr std::array<std::string_view, 1> feature_branch = {"feature"};
    ASSERT_EQ(hyper::command::dispatch("branch", feature_branch), 0);
    write_file(repository_path / "main.txt", std::array{std::byte{'m'}});
    constexpr std::array<std::string_view, 1> add_main = {"main.txt"};
    constexpr std::array<std::string_view, 2> main_commit = {"-m", "main"};
    ASSERT_EQ(hyper::command::dispatch("add", add_main), 0);
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", main_commit), 0);
    testing::internal::GetCapturedStdout();

    ASSERT_EQ(hyper::command::dispatch("switch", feature_branch), 0);
    write_file(repository_path / "feature.txt", std::array{std::byte{'f'}});
    constexpr std::array<std::string_view, 1> add_feature = {"feature.txt"};
    constexpr std::array<std::string_view, 2> feature_commit = {"-m", "feature"};
    ASSERT_EQ(hyper::command::dispatch("add", add_feature), 0);
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("commit", feature_commit), 0);
    testing::internal::GetCapturedStdout();

    constexpr std::array<std::string_view, 1> main_branch = {"main"};
    ASSERT_EQ(hyper::command::dispatch("switch", main_branch), 0);
    testing::internal::CaptureStdout();
    ASSERT_EQ(hyper::command::dispatch("merge", feature_branch), 0);
    EXPECT_EQ(
        testing::internal::GetCapturedStdout(),
        "Merge prepared.\n"
        "hint: run 'hyperGit commit -m <message>' to create the merge commit.\n"
    );
    EXPECT_TRUE(std::filesystem::exists(repository_path / "main.txt"));
    EXPECT_TRUE(std::filesystem::exists(repository_path / "feature.txt"));
}

TEST(CommandTest, MergeRejectsInvalidInvocationWithUsage) {
    const std::span<const std::string_view> no_args;

    testing::internal::CaptureStderr();
    EXPECT_NE(hyper::command::dispatch("merge", no_args), 0);
    EXPECT_EQ(
        testing::internal::GetCapturedStderr(),
        "error: 'merge' requires exactly one branch name\n"
        "usage: hyperGit merge <branch>\n"
    );
}
