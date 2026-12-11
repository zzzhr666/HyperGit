#include "index/cache_file.hpp"
#include "index/staging.hpp"
#include "repository/repository.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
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
            ("hypergit-index-update-test-" + std::to_string(unique_suffix));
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
    return {
        .work_tree = work_tree,
        .metadata_dir = work_tree / hyper::RepositoryDirectoryName,
        .objects_dir = work_tree / hyper::RepositoryDirectoryName /
                       hyper::ObjectsDirectoryName,
    };
}

hyper::CacheEntry make_entry(
    const std::filesystem::path& path,
    const std::byte marker
) {
    hyper::CacheEntry entry{
        .modified_time_ns = 123,
        .file_size = 456,
        .path = path,
    };
    entry.obj_id.fill(marker);
    return entry;
}

std::filesystem::path index_path(const hyper::Repository& repository) {
    return repository.metadata_dir / hyper::IndexFileName;
}

} // namespace

TEST(IndexUpdateTest, EmptyInputDoesNotCreateIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const std::span<const hyper::CacheEntry> entries;

    EXPECT_TRUE(repository.index().update(entries,{}));
    EXPECT_FALSE(std::filesystem::exists(index_path(repository)));
}

TEST(IndexUpdateTest, CreatesSortedIndexFromUnorderedEntries) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const std::array entries{
        make_entry("src/z.cpp", std::byte{0x02}),
        make_entry("README.md", std::byte{0x01}),
        make_entry("src/a.cpp", std::byte{0x03}),
    };

    ASSERT_TRUE(repository.index().update(entries,{}));
    const auto index = hyper::cache::read_cache_file(index_path(repository));

    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 3U);
    EXPECT_EQ(index->entries[0].path, "README.md");
    EXPECT_EQ(index->entries[1].path, std::filesystem::path("src") / "a.cpp");
    EXPECT_EQ(index->entries[2].path, std::filesystem::path("src") / "z.cpp");
}

TEST(IndexUpdateTest, InsertsIntoExistingSortedIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const std::array initial_entries{
        make_entry("a.txt", std::byte{0x01}),
        make_entry("c.txt", std::byte{0x03}),
    };
    ASSERT_TRUE(repository.index().update(initial_entries,{}));

    const std::array new_entries{
        make_entry("b.txt", std::byte{0x02}),
    };
    ASSERT_TRUE(repository.index().update(new_entries,{}));
    const auto index = hyper::cache::read_cache_file(index_path(repository));

    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 3U);
    EXPECT_EQ(index->entries[0].path, "a.txt");
    EXPECT_EQ(index->entries[1].path, "b.txt");
    EXPECT_EQ(index->entries[2].path, "c.txt");
}

TEST(IndexUpdateTest, ReplacesExistingEntryWithSamePath) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const std::array first_entries{
        make_entry("file.txt", std::byte{0x01}),
    };
    ASSERT_TRUE(repository.index().update(first_entries,{}));

    const auto replacement = make_entry("file.txt", std::byte{0x02});
    ASSERT_TRUE(repository.index().update(std::array{replacement},{}));
    const auto index = hyper::cache::read_cache_file(index_path(repository));

    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 1U);
    EXPECT_EQ(index->entries.front().obj_id, replacement.obj_id);
}

TEST(IndexUpdateTest, RemovesEntriesAndPreservesPathOrder) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    ASSERT_TRUE(repository.index().update(std::array{
                make_entry("a.txt", std::byte{0x01}),
                make_entry("b.txt", std::byte{0x02}),
                make_entry("c.txt", std::byte{0x03}),
                },{}));

    const std::array<std::filesystem::path, 1> removals = {"b.txt"};
    const std::span<const hyper::CacheEntry> no_upserts;
    ASSERT_TRUE(repository.index().update(no_upserts, removals));

    const auto index = hyper::cache::read_cache_file(index_path(repository));
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 2U);
    EXPECT_EQ(index->entries[0].path, "a.txt");
    EXPECT_EQ(index->entries[1].path, "c.txt");
}

TEST(IndexUpdateTest, AppliesUpsertsAndRemovalsInOneUpdate) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const auto old_entry = make_entry("old.txt", std::byte{0x01});
    ASSERT_TRUE(repository.index().update(std::array{old_entry},{}));

    const auto new_entry = make_entry("new.txt", std::byte{0x02});
    const std::array<std::filesystem::path, 1> removals = {"old.txt"};
    ASSERT_TRUE(repository.index().update(std::array{new_entry}, removals));

    const auto index = hyper::cache::read_cache_file(index_path(repository));
    ASSERT_TRUE(index.has_value());
    ASSERT_EQ(index->entries.size(), 1U);
    EXPECT_EQ(index->entries.front().path, "new.txt");
    EXPECT_EQ(index->entries.front().obj_id, new_entry.obj_id);
}

TEST(IndexUpdateTest, RemovingFromMissingIndexDoesNotCreateIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const std::array<std::filesystem::path, 1> removals = {
        "missing.txt",
    };
    const std::span<const hyper::CacheEntry> no_upserts;

    EXPECT_TRUE(repository.index().update(no_upserts, removals));
    EXPECT_FALSE(std::filesystem::exists(index_path(repository)));
}

TEST(IndexUpdateTest, DoesNotOverwriteUnreadableExistingIndex) {
    TemporaryDirectory temporary_directory;
    const auto repository = initialize_repository(
        temporary_directory.path() / "repository"
    );
    const auto path = index_path(repository);
    const std::array<std::byte, 3> invalid_bytes{
        std::byte{0x01},
        std::byte{0x02},
        std::byte{0x03},
    };
    {
        std::ofstream file(path, std::ios::binary);
        ASSERT_TRUE(file.is_open());
        file.write(
            reinterpret_cast<const char*>(invalid_bytes.data()),
            static_cast<std::streamsize>(invalid_bytes.size())
        );
        ASSERT_TRUE(file.good());
    }

    EXPECT_FALSE(repository.index().update(
        std::array{make_entry("file.txt", std::byte{0x01})},{}
    ));

    std::ifstream file(path, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    std::array<std::byte, invalid_bytes.size()> actual_bytes{};
    file.read(
        reinterpret_cast<char*>(actual_bytes.data()),
        static_cast<std::streamsize>(actual_bytes.size())
    );
    ASSERT_EQ(file.gcount(), static_cast<std::streamsize>(actual_bytes.size()));
    EXPECT_EQ(actual_bytes, invalid_bytes);
}
