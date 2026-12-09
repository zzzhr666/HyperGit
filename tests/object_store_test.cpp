#include "storage/object_store.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "storage/compression.hpp"
#include "object/object_id.hpp"

namespace {

class TemporaryObjectStore {
public:
    TemporaryObjectStore() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-object-store-" + std::to_string(unique_suffix));
        std::filesystem::create_directories(path_);
    }

    ~TemporaryObjectStore() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    [[nodiscard]] const std::filesystem::path& path() const {
        return path_;
    }

private:
    std::filesystem::path path_;
};

hyper::ObjectId test_object_id() {
    constexpr std::string_view hex =
        "473a0f4c3be8a93681a267e3b1e9a7dc"
        "da1185436fe141f7749120a303721813";

    const auto object_id = hyper::ObjectId::from_hex(hex);
    EXPECT_TRUE(object_id.has_value());
    return *object_id;
}

std::vector<std::byte> test_object() {
    return {
        std::byte{'b'}, std::byte{'l'}, std::byte{'o'}, std::byte{'b'},
        std::byte{' '}, std::byte{'5'}, std::byte{'\0'},
        std::byte{'h'}, std::byte{'e'}, std::byte{'l'}, std::byte{'l'}, std::byte{'o'}
    };
}

} // namespace

TEST(ObjectStoreTest, SplitsObjectIdIntoDirectoryAndFileName) {
    const auto object_id = test_object_id();
    const std::filesystem::path objects_root = ".hypergit/objects";

    const auto actual = hyper::ObjectStore{objects_root}.path_for(object_id);
    const auto expected =
        objects_root
        / "47"
        / "3a0f4c3be8a93681a267e3b1e9a7dcda1185436fe141f7749120a303721813";

    EXPECT_EQ(actual, expected);
}

TEST(ObjectStoreTest, WorksWhenObjectsRootDoesNotExist) {
    const auto object_id = test_object_id();
    const std::filesystem::path objects_root =
        "directory-that-does-not-exist/.hypergit/objects";

    const auto actual = hyper::ObjectStore{objects_root}.path_for(object_id);

    EXPECT_EQ(
        actual,
        objects_root
        / "47"
        / "3a0f4c3be8a93681a267e3b1e9a7dcda1185436fe141f7749120a303721813"
    );
}

TEST(ObjectStoreTest, NormalizesRootWithTrailingSeparator) {
    const auto object_id = test_object_id();
    const std::filesystem::path root_without_separator = ".hypergit/objects";
    const std::filesystem::path root_with_separator = ".hypergit/objects/";

    EXPECT_EQ(
        hyper::ObjectStore{root_without_separator}.path_for(object_id),
        hyper::ObjectStore{root_with_separator}.path_for(object_id)
    );
}

TEST(ObjectStoreTest, DifferentObjectIdsProduceDifferentPaths) {
    const auto first = test_object_id();
    const auto second = hyper::ObjectId::from_hex(
        "8aec4e4876f854f688d0ebfc8f37598f"
        "38e5fd6903cccc850ca36591175aeb60"
    );

    ASSERT_TRUE(second.has_value());

    EXPECT_NE(
        hyper::ObjectStore{".hypergit/objects"}.path_for(first),
        hyper::ObjectStore{".hypergit/objects"}.path_for(*second)
    );
}

TEST(ObjectStoreTest, WritesAndReadsObject) {
    TemporaryObjectStore store;
    const auto object = test_object();

    const hyper::ObjectStore object_store{store.path()};
    const auto object_id = object_store.write(object);

    ASSERT_TRUE(object_id.has_value());
    const auto object_path = object_store.path_for(*object_id);
    EXPECT_TRUE(std::filesystem::is_regular_file(object_path));

    const auto actual = object_store.read(*object_id);

    ASSERT_TRUE(actual.has_value());
    EXPECT_EQ(*actual, object);
}

TEST(ObjectStoreTest, StoresCompressedObjectBytesOnDisk) {
    TemporaryObjectStore store;
    const auto object = test_object();

    const hyper::ObjectStore object_store{store.path()};
    const auto object_id = object_store.write(object);

    ASSERT_TRUE(object_id.has_value());
    const auto object_path = object_store.path_for(*object_id);
    std::ifstream file(object_path, std::ios::binary);
    ASSERT_TRUE(file.is_open());

    const auto compressed_size = std::filesystem::file_size(object_path);
    std::vector<std::byte> stored_bytes(compressed_size);
    if (compressed_size != 0) {
        file.read(
            reinterpret_cast<char*>(stored_bytes.data()),
            static_cast<std::streamsize>(compressed_size)
        );
    }
    ASSERT_TRUE(file || file.eof());

    EXPECT_NE(stored_bytes, object);

    const auto decompressed = hyper::compression::decompress(stored_bytes);
    ASSERT_TRUE(decompressed.has_value());
    EXPECT_EQ(*decompressed, object);
}

TEST(ObjectStoreTest, ReadingMissingObjectFails) {
    TemporaryObjectStore store;

    const hyper::ObjectStore object_store{store.path()};
    const auto actual = object_store.read(test_object_id());

    EXPECT_FALSE(actual.has_value());
}

TEST(ObjectStoreTest, ReadingTamperedObjectFailsChecksumValidation) {
    TemporaryObjectStore store;
    const auto object = test_object();
    const hyper::ObjectStore object_store{store.path()};
    const auto object_id = object_store.write(object);

    ASSERT_TRUE(object_id.has_value());

    const auto object_path = object_store.path_for(*object_id);
    std::fstream file(object_path, std::ios::binary | std::ios::in | std::ios::out);
    ASSERT_TRUE(file.is_open());
    file.seekp(0);
    constexpr char tampered_byte = 'x';
    file.write(&tampered_byte, 1);
    ASSERT_TRUE(file);
    file.close();

    const auto actual = object_store.read(*object_id);

    EXPECT_FALSE(actual.has_value());
}
