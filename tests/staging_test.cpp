#include "index/staging.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

#include "object/blob.hpp"
#include "repository/repository.hpp"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-staging-test-" + std::to_string(unique_suffix));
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

hyper::Repository initialize_repository(const std::filesystem::path& work_tree) {
    EXPECT_TRUE(hyper::init_repository(work_tree));

    return {
        .work_tree = work_tree,
        .metadata_dir = work_tree / hyper::RepositoryDirectoryName,
        .objects_dir = work_tree / hyper::RepositoryDirectoryName /
                       hyper::ObjectsDirectoryName,
    };
}

} // namespace

TEST(StagingTest, StagesBinaryFileAndWritesBlob) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const auto working_directory = repository.work_tree / "src";
    const auto file_path = working_directory / "data.bin";
    const std::array content{
        std::byte{0x00},
        std::byte{0x7F},
        std::byte{0xFF},
        std::byte{0x00},
    };
    ASSERT_TRUE(std::filesystem::create_directories(working_directory));
    write_file(file_path, content);

    const auto entry = hyper::stage_file(
        repository,
        working_directory,
        "data.bin"
    );

    ASSERT_TRUE(entry.has_value());
    EXPECT_EQ(entry->path, std::filesystem::path("src") / "data.bin");
    EXPECT_EQ(entry->file_size, content.size());
    EXPECT_EQ(entry->mode, hyper::FileMode::Regular);

    auto object_id_bytes = entry->obj_id;
    const auto object_id = hyper::ObjectId::from_digest(object_id_bytes);
    ASSERT_TRUE(object_id.has_value());
    const auto blob = hyper::read_blob(repository.objects_dir, *object_id);
    ASSERT_TRUE(blob.has_value());
    EXPECT_EQ(*blob, std::vector<std::byte>(content.begin(), content.end()));
}

#ifndef _WIN32
TEST(StagingTest, StagesExecutableFileWithExecutableMode) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const auto file_path = repository.work_tree / "script";
    write_file(file_path, std::array{std::byte{'x'}});

    std::error_code error;
    std::filesystem::permissions(
        file_path,
        std::filesystem::perms::owner_exec,
        std::filesystem::perm_options::add,
        error
    );
    ASSERT_FALSE(error);

    const auto entry = hyper::stage_file(
        repository,
        repository.work_tree,
        "script"
    );

    ASSERT_TRUE(entry.has_value());
    EXPECT_EQ(entry->mode, hyper::FileMode::Executable);
}
#endif

TEST(StagingTest, RejectsMissingFile) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );

    EXPECT_FALSE(hyper::stage_file(
        repository,
        repository.work_tree,
        "missing.txt"
    ).has_value());
}

TEST(StagingTest, RejectsDirectory) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const auto directory_path = repository.work_tree / "directory";
    ASSERT_TRUE(std::filesystem::create_directory(directory_path));

    EXPECT_FALSE(hyper::stage_file(
        repository,
        repository.work_tree,
        "directory"
    ).has_value());
}

TEST(StagingTest, RejectsPathOutsideRepository) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const auto outside_path = temporary_directory.path() / "outside.txt";
    write_file(outside_path, std::array{std::byte{'x'}});

    EXPECT_FALSE(hyper::stage_file(
        repository,
        repository.work_tree,
        outside_path
    ).has_value());
}

TEST(StagingTest, RejectsRepositoryMetadataFile) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const auto metadata_file = repository.metadata_dir / "internal";
    write_file(metadata_file, std::array{std::byte{'x'}});

    EXPECT_FALSE(hyper::stage_file(
        repository,
        repository.work_tree,
        metadata_file
    ).has_value());
}

TEST(StagingTest, RejectsSymbolicLink) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const auto target_path = repository.work_tree / "target.txt";
    const auto link_path = repository.work_tree / "link.txt";
    write_file(target_path, std::array{std::byte{'x'}});

    std::error_code error;
    std::filesystem::create_symlink(target_path, link_path, error);
    if (error) {
        GTEST_SKIP() << "symbolic links are unavailable: " << error.message();
    }

    EXPECT_FALSE(hyper::stage_file(
        repository,
        repository.work_tree,
        "link.txt"
    ).has_value());
}
