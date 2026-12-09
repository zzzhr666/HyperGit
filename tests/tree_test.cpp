#include "object/tree.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "storage/object_store.hpp"

namespace {

class TemporaryObjectStore {
public:
    TemporaryObjectStore() {
        const auto unique_suffix =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("hypergit-tree-test-" + std::to_string(unique_suffix));
        std::filesystem::create_directories(path_);
    }

    ~TemporaryObjectStore() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    [[nodiscard]] const std::filesystem::path& path() const {
        return path_;
    }

private:
    std::filesystem::path path_;
};

hyper::ObjectId object_id_from_hex(const std::string_view hex) {
    const auto object_id = hyper::ObjectId::from_hex(hex);
    EXPECT_TRUE(object_id.has_value());
    return *object_id;
}

hyper::TreeEntry make_entry(
    const hyper::TreeEntryMode mode,
    std::string name,
    const std::string_view object_id_hex
) {
    return {
        .mode = mode,
        .name = std::move(name),
        .object_id = object_id_from_hex(object_id_hex),
    };
}

hyper::Tree make_tree(
    const std::initializer_list<hyper::TreeEntry> entries
) {
    hyper::Tree tree;
    for (const auto& entry : entries) {
        EXPECT_TRUE(tree.insert(entry));
    }
    return tree;
}

hyper::CacheEntry make_cache_entry(
    const std::filesystem::path& path,
    const hyper::FileMode mode,
    const std::string_view object_id_hex
) {
    const auto object_id = object_id_from_hex(object_id_hex);
    return {
        .mode = mode,
        .obj_id = object_id.data(),
        .path = path,
    };
}

const hyper::TreeEntry* find_entry(
    const hyper::Tree& tree,
    const std::string_view name
) {
    for (const auto& entry : tree.entries()) {
        if (entry.name == name) {
            return &entry;
        }
    }
    return nullptr;
}

void append_ascii(
    std::vector<std::byte>& destination,
    const std::string_view text
) {
    for (const auto character : text) {
        destination.push_back(static_cast<std::byte>(
            static_cast<unsigned char>(character)
        ));
    }
}

std::vector<std::byte> encoded_tree_bytes(
    const std::vector<std::byte>& payload
) {
    std::vector<std::byte> result;
    append_ascii(result, "tree ");
    append_ascii(result, std::to_string(payload.size()));
    result.push_back(std::byte{0});
    result.insert(result.end(), payload.begin(), payload.end());
    return result;
}

void append_tree_entry(
    std::vector<std::byte>& payload,
    const std::string_view mode,
    const std::string_view name,
    const hyper::ObjectId& object_id
) {
    append_ascii(payload, mode);
    payload.push_back(std::byte{' '});
    append_ascii(payload, name);
    payload.push_back(std::byte{0});
    const auto object_id_bytes = object_id.data();
    payload.insert(
        payload.end(),
        object_id_bytes.begin(),
        object_id_bytes.end()
    );
}

} // namespace

TEST(TreeTest, EncodesEmptyTree) {
    const hyper::Tree tree;

    const auto encoded = hyper::encode_tree(tree);

    ASSERT_TRUE(encoded.has_value());
    const auto expected = std::vector<std::byte>{
        std::byte{'t'},
        std::byte{'r'},
        std::byte{'e'},
        std::byte{'e'},
        std::byte{' '},
        std::byte{'0'},
        std::byte{0},
    };
    EXPECT_EQ(*encoded, expected);
}

TEST(TreeTest, EncodesRegularBlobEntryUsingRawObjectIdBytes) {
    const auto object_id = object_id_from_hex(
        "00112233445566778899aabbccddeeff"
        "0123456789abcdef0123456789abcdef"
    );
    const auto tree = make_tree({
        {
            .mode = hyper::TreeEntryMode::RegularBlob,
            .name = "file.txt",
            .object_id = object_id,
        },
    });

    const auto encoded = hyper::encode_tree(tree);

    ASSERT_TRUE(encoded.has_value());
    std::vector<std::byte> payload;
    append_ascii(payload, "100644 file.txt");
    payload.push_back(std::byte{0});
    const auto object_id_bytes = object_id.data();
    payload.insert(
        payload.end(),
        object_id_bytes.begin(),
        object_id_bytes.end()
    );
    EXPECT_EQ(*encoded, encoded_tree_bytes(payload));
}

TEST(TreeTest, EncodesExecutableBlobAndDirectoryEntries) {
    const auto tree = make_tree({
        make_entry(
            hyper::TreeEntryMode::ExecutableBlob,
            "run",
            "11111111111111111111111111111111"
            "11111111111111111111111111111111"
        ),
        make_entry(
            hyper::TreeEntryMode::Directory,
            "src",
            "22222222222222222222222222222222"
            "22222222222222222222222222222222"
        ),
    });

    const auto encoded = hyper::encode_tree(tree);
    ASSERT_TRUE(encoded.has_value());
    std::vector<std::byte> payload;
    append_ascii(payload, "100755 run");
    payload.push_back(std::byte{0});
    const auto run_id = tree.entries()[0].object_id.data();
    payload.insert(payload.end(), run_id.begin(), run_id.end());
    append_ascii(payload, "40000 src");
    payload.push_back(std::byte{0});
    const auto src_id = tree.entries()[1].object_id.data();
    payload.insert(payload.end(), src_id.begin(), src_id.end());
    EXPECT_EQ(*encoded, encoded_tree_bytes(payload));
}

TEST(TreeTest, InsertMaintainsCanonicalGitTreeOrder) {
    hyper::Tree tree;
    ASSERT_TRUE(tree.insert(make_entry(
        hyper::TreeEntryMode::Directory,
        "foo",
        "33333333333333333333333333333333"
        "33333333333333333333333333333333"
    )));
    ASSERT_TRUE(tree.insert(make_entry(
        hyper::TreeEntryMode::RegularBlob,
        "foo.bar",
        "44444444444444444444444444444444"
        "44444444444444444444444444444444"
    )));
    ASSERT_TRUE(tree.insert(make_entry(
        hyper::TreeEntryMode::RegularBlob,
        "alpha",
        "55555555555555555555555555555555"
        "55555555555555555555555555555555"
    )));

    ASSERT_EQ(tree.entries().size(), 3U);
    EXPECT_EQ(tree.entries()[0].name, "alpha");
    EXPECT_EQ(tree.entries()[1].name, "foo.bar");
    EXPECT_EQ(tree.entries()[2].name, "foo");
    EXPECT_EQ(tree.entries()[2].mode, hyper::TreeEntryMode::Directory);
}

TEST(TreeTest, InsertRejectsInvalidEntryNamesAndModesWithoutMutation) {
    const auto object_id = object_id_from_hex(
        "66666666666666666666666666666666"
        "66666666666666666666666666666666"
    );
    hyper::Tree tree;
    const auto valid_entry = hyper::TreeEntry{
        .mode = hyper::TreeEntryMode::RegularBlob,
        .name = "kept.txt",
        .object_id = object_id,
    };
    ASSERT_TRUE(tree.insert(valid_entry));

    for (const auto& entry : std::array{
             hyper::TreeEntry{
                 .mode = hyper::TreeEntryMode::RegularBlob,
                 .name = "",
                 .object_id = object_id,
             },
             hyper::TreeEntry{
                 .mode = hyper::TreeEntryMode::RegularBlob,
                 .name = ".",
                 .object_id = object_id,
             },
             hyper::TreeEntry{
                 .mode = hyper::TreeEntryMode::RegularBlob,
                 .name = "..",
                 .object_id = object_id,
             },
             hyper::TreeEntry{
                 .mode = hyper::TreeEntryMode::RegularBlob,
                 .name = "dir/file.txt",
                 .object_id = object_id,
             },
             hyper::TreeEntry{
                 .mode = hyper::TreeEntryMode::RegularBlob,
                 .name = "dir\\file.txt",
                 .object_id = object_id,
             },
             hyper::TreeEntry{
                 .mode = hyper::TreeEntryMode::RegularBlob,
                 .name = std::string{"nul\0name", 8},
                 .object_id = object_id,
             },
             hyper::TreeEntry{
                 .mode = static_cast<hyper::TreeEntryMode>(0100600),
                 .name = "file.txt",
                 .object_id = object_id,
             },
         }) {
        EXPECT_FALSE(tree.insert(entry));
        ASSERT_EQ(tree.entries().size(), 1U);
        EXPECT_EQ(tree.entries().front().name, "kept.txt");
    }
}

TEST(TreeTest, InsertRejectsDuplicateNamesRegardlessOfEntryMode) {
    hyper::Tree tree;
    ASSERT_TRUE(tree.insert(make_entry(
        hyper::TreeEntryMode::RegularBlob,
        "same",
        "77777777777777777777777777777777"
        "77777777777777777777777777777777"
    )));

    EXPECT_FALSE(tree.insert(make_entry(
        hyper::TreeEntryMode::Directory,
        "same",
        "88888888888888888888888888888888"
        "88888888888888888888888888888888"
    )));
    ASSERT_EQ(tree.entries().size(), 1U);
    EXPECT_EQ(tree.entries().front().mode, hyper::TreeEntryMode::RegularBlob);
}

TEST(TreeTest, DecodesCanonicalTreeIntoEquivalentEntries) {
    const auto source = make_tree({
        make_entry(
            hyper::TreeEntryMode::RegularBlob,
            "README.md",
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
        ),
        make_entry(
            hyper::TreeEntryMode::Directory,
            "src",
            "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
            "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
        ),
    });
    const auto encoded = hyper::encode_tree(source);
    ASSERT_TRUE(encoded.has_value());

    const auto decoded = hyper::decode_tree(*encoded);

    ASSERT_TRUE(decoded.has_value());
    ASSERT_EQ(decoded->entries().size(), source.entries().size());
    for (std::size_t i = 0; i < source.entries().size(); ++i) {
        EXPECT_EQ(decoded->entries()[i].mode, source.entries()[i].mode);
        EXPECT_EQ(decoded->entries()[i].name, source.entries()[i].name);
        EXPECT_EQ(
            decoded->entries()[i].object_id,
            source.entries()[i].object_id
        );
    }
}

TEST(TreeTest, DecodeRejectsMalformedAndNonCanonicalRepresentations) {
    const auto object_id = object_id_from_hex(
        "cccccccccccccccccccccccccccccccc"
        "cccccccccccccccccccccccccccccccc"
    );

    const std::vector<std::byte> non_canonical_empty{
        std::byte{'t'},
        std::byte{'r'},
        std::byte{'e'},
        std::byte{'e'},
        std::byte{' '},
        std::byte{'0'},
        std::byte{'0'},
        std::byte{0},
    };
    EXPECT_FALSE(hyper::decode_tree(non_canonical_empty).has_value());

    std::vector<std::byte> non_canonical_mode_payload;
    append_tree_entry(
        non_canonical_mode_payload,
        "0100644",
        "file.txt",
        object_id
    );
    EXPECT_FALSE(hyper::decode_tree(
        encoded_tree_bytes(non_canonical_mode_payload)
    ).has_value());

    std::vector<std::byte> truncated_object_id_payload;
    append_ascii(truncated_object_id_payload, "100644 file.txt");
    truncated_object_id_payload.push_back(std::byte{0});
    const auto object_id_bytes = object_id.data();
    truncated_object_id_payload.insert(
        truncated_object_id_payload.end(),
        object_id_bytes.begin(),
        object_id_bytes.end() - 1
    );
    EXPECT_FALSE(hyper::decode_tree(
        encoded_tree_bytes(truncated_object_id_payload)
    ).has_value());
}

TEST(TreeTest, DecodeNormalizesUnorderedEntriesThroughTreeInsertion) {
    const auto object_id = object_id_from_hex(
        "dddddddddddddddddddddddddddddddd"
        "dddddddddddddddddddddddddddddddd"
    );
    std::vector<std::byte> payload;
    append_tree_entry(payload, "100644", "z.txt", object_id);
    append_tree_entry(payload, "100644", "a.txt", object_id);

    const auto decoded = hyper::decode_tree(encoded_tree_bytes(payload));

    ASSERT_TRUE(decoded.has_value());
    ASSERT_EQ(decoded->entries().size(), 2U);
    EXPECT_EQ(decoded->entries()[0].name, "a.txt");
    EXPECT_EQ(decoded->entries()[1].name, "z.txt");
}

TEST(TreeTest, WritesAndReadsEmptyTreeThroughObjectStore) {
    TemporaryObjectStore store;
    const hyper::ObjectStore object_store{store.path()};
    const hyper::Tree tree;

    const auto object_id = hyper::write_tree(object_store, tree);

    ASSERT_TRUE(object_id.has_value());
    const auto stored_object = object_store.read(*object_id);
    ASSERT_TRUE(stored_object.has_value());
    ASSERT_TRUE(hyper::encode_tree(tree).has_value());
    EXPECT_EQ(*stored_object, *hyper::encode_tree(tree));

    const auto read_tree = hyper::read_tree(object_store, *object_id);
    ASSERT_TRUE(read_tree.has_value());
    EXPECT_TRUE(read_tree->entries().empty());
}

TEST(TreeTest, WritesAndReadsTreeEntriesThroughObjectStore) {
    TemporaryObjectStore store;
    const hyper::ObjectStore object_store{store.path()};
    const auto tree = make_tree({
        make_entry(
            hyper::TreeEntryMode::RegularBlob,
            "README.md",
            "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"
            "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"
        ),
        make_entry(
            hyper::TreeEntryMode::Directory,
            "src",
            "ffffffffffffffffffffffffffffffff"
            "ffffffffffffffffffffffffffffffff"
        ),
    });

    const auto object_id = hyper::write_tree(object_store, tree);

    ASSERT_TRUE(object_id.has_value());
    const auto read_tree = hyper::read_tree(object_store, *object_id);
    ASSERT_TRUE(read_tree.has_value());
    ASSERT_EQ(read_tree->entries().size(), tree.entries().size());
    for (std::size_t i = 0; i < tree.entries().size(); ++i) {
        EXPECT_EQ(read_tree->entries()[i].mode, tree.entries()[i].mode);
        EXPECT_EQ(read_tree->entries()[i].name, tree.entries()[i].name);
        EXPECT_EQ(
            read_tree->entries()[i].object_id,
            tree.entries()[i].object_id
        );
    }
}

TEST(TreeTest, ReadingMissingTreeFails) {
    TemporaryObjectStore store;
    const hyper::ObjectStore object_store{store.path()};
    const auto object_id = object_id_from_hex(
        "0123456789abcdef0123456789abcdef"
        "0123456789abcdef0123456789abcdef"
    );

    EXPECT_FALSE(hyper::read_tree(object_store, object_id).has_value());
}

TEST(TreeTest, RejectsStoredObjectThatIsNotAnEncodedTree) {
    TemporaryObjectStore store;
    const hyper::ObjectStore object_store{store.path()};
    const std::array invalid_object{
        std::byte{'b'},
        std::byte{'l'},
        std::byte{'o'},
        std::byte{'b'},
        std::byte{' '},
        std::byte{'0'},
        std::byte{0},
    };
    const auto object_id = object_store.write(invalid_object);
    ASSERT_TRUE(object_id.has_value());

    EXPECT_FALSE(hyper::read_tree(object_store, *object_id).has_value());
}

TEST(TreeTest, WritesNestedDirectoryTreesFromFlatIndex) {
    TemporaryObjectStore store;
    const hyper::ObjectStore object_store{store.path()};
    const std::array entries{
        make_cache_entry(
            "README.md",
            hyper::FileMode::Regular,
            "01010101010101010101010101010101"
            "01010101010101010101010101010101"
        ),
        make_cache_entry(
            std::filesystem::path("src") / "main.cpp",
            hyper::FileMode::Executable,
            "02020202020202020202020202020202"
            "02020202020202020202020202020202"
        ),
        make_cache_entry(
            std::filesystem::path("src") / "lib" / "text.cpp",
            hyper::FileMode::Regular,
            "03030303030303030303030303030303"
            "03030303030303030303030303030303"
        ),
    };

    const auto root_id = hyper::write_tree_from_index(object_store, entries);

    ASSERT_TRUE(root_id.has_value());
    const auto root = hyper::read_tree(object_store, *root_id);
    ASSERT_TRUE(root.has_value());
    ASSERT_EQ(root->entries().size(), 2U);
    const auto* readme = find_entry(*root, "README.md");
    const auto* src = find_entry(*root, "src");
    ASSERT_NE(readme, nullptr);
    ASSERT_NE(src, nullptr);
    EXPECT_EQ(readme->mode, hyper::TreeEntryMode::RegularBlob);
    EXPECT_EQ(src->mode, hyper::TreeEntryMode::Directory);

    const auto src_tree = hyper::read_tree(object_store, src->object_id);
    ASSERT_TRUE(src_tree.has_value());
    ASSERT_EQ(src_tree->entries().size(), 2U);
    const auto* main = find_entry(*src_tree, "main.cpp");
    const auto* lib = find_entry(*src_tree, "lib");
    ASSERT_NE(main, nullptr);
    ASSERT_NE(lib, nullptr);
    EXPECT_EQ(main->mode, hyper::TreeEntryMode::ExecutableBlob);
    EXPECT_EQ(lib->mode, hyper::TreeEntryMode::Directory);

    const auto lib_tree = hyper::read_tree(object_store, lib->object_id);
    ASSERT_TRUE(lib_tree.has_value());
    ASSERT_EQ(lib_tree->entries().size(), 1U);
    EXPECT_EQ(lib_tree->entries().front().name, "text.cpp");
    EXPECT_EQ(
        lib_tree->entries().front().mode,
        hyper::TreeEntryMode::RegularBlob
    );
}

TEST(TreeTest, WriteTreeFromIndexRejectsDuplicateAndConflictingPaths) {
    TemporaryObjectStore store;
    const hyper::ObjectStore object_store{store.path()};
    const auto first = make_cache_entry(
        "same.txt",
        hyper::FileMode::Regular,
        "04040404040404040404040404040404"
        "04040404040404040404040404040404"
    );
    const auto duplicate = make_cache_entry(
        "same.txt",
        hyper::FileMode::Executable,
        "05050505050505050505050505050505"
        "05050505050505050505050505050505"
    );
    const auto directory_conflict = make_cache_entry(
        std::filesystem::path("same.txt") / "child.txt",
        hyper::FileMode::Regular,
        "06060606060606060606060606060606"
        "06060606060606060606060606060606"
    );

    EXPECT_FALSE(hyper::write_tree_from_index(
        object_store,
        std::array{first, duplicate}
    ).has_value());
    EXPECT_FALSE(hyper::write_tree_from_index(
        object_store,
        std::array{first, directory_conflict}
    ).has_value());
}

