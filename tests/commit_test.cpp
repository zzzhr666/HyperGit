#include "object/commit.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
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
            ("hypergit-commit-test-" + std::to_string(unique_suffix));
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

hyper::CommitSignature make_signature(
    std::string name,
    std::string email,
    const std::int64_t timestamp,
    const std::int32_t utc_offset_minutes
) {
    return {
        .name = std::move(name),
        .email = std::move(email),
        .timestamp = timestamp,
        .utc_offset_minutes = utc_offset_minutes,
    };
}

hyper::Commit make_commit() {
    return {
        .tree = object_id_from_hex(
            "00112233445566778899aabbccddeeff"
            "0123456789abcdef0123456789abcdef"
        ),
        .author = make_signature(
            "Ada Lovelace",
            "ada@example.com",
            1'700'000'000,
            8 * 60
        ),
        .committer = make_signature(
            "Grace Hopper",
            "grace@example.com",
            1'700'000'001,
            -(5 * 60 + 30)
        ),
        .message = "Initial snapshot\n",
    };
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

std::vector<std::byte> encoded_commit_bytes(
    const std::string_view payload
) {
    std::vector<std::byte> result;
    append_ascii(result, "commit ");
    append_ascii(result, std::to_string(payload.size()));
    result.push_back(std::byte{0});
    append_ascii(result, payload);
    return result;
}

void expect_same_signature(
    const hyper::CommitSignature& actual,
    const hyper::CommitSignature& expected
) {
    EXPECT_EQ(actual.name, expected.name);
    EXPECT_EQ(actual.email, expected.email);
    EXPECT_EQ(actual.timestamp, expected.timestamp);
    EXPECT_EQ(actual.utc_offset_minutes, expected.utc_offset_minutes);
}

} // namespace

TEST(CommitTest, EncodesInitialCommitUsingCanonicalPayloadFormat) {
    const auto commit = make_commit();

    const auto encoded = hyper::encode_commit(commit);

    ASSERT_TRUE(encoded.has_value());
    const auto expected_payload =
        "tree 00112233445566778899aabbccddeeff"
        "0123456789abcdef0123456789abcdef\n"
        "author Ada Lovelace <ada@example.com> 1700000000 +0800\n"
        "committer Grace Hopper <grace@example.com> 1700000001 -0530\n"
        "\n"
        "Initial snapshot\n";
    EXPECT_EQ(*encoded, encoded_commit_bytes(expected_payload));
}

TEST(CommitTest, EncodesParentsInSuppliedOrder) {
    auto commit = make_commit();
    const auto first_parent = object_id_from_hex(
        "11111111111111111111111111111111"
        "11111111111111111111111111111111"
    );
    const auto second_parent = object_id_from_hex(
        "22222222222222222222222222222222"
        "22222222222222222222222222222222"
    );
    commit.parents = {first_parent, second_parent};

    const auto encoded = hyper::encode_commit(commit);

    ASSERT_TRUE(encoded.has_value());
    const auto expected_payload =
        "tree 00112233445566778899aabbccddeeff"
        "0123456789abcdef0123456789abcdef\n"
        "parent 11111111111111111111111111111111"
        "11111111111111111111111111111111\n"
        "parent 22222222222222222222222222222222"
        "22222222222222222222222222222222\n"
        "author Ada Lovelace <ada@example.com> 1700000000 +0800\n"
        "committer Grace Hopper <grace@example.com> 1700000001 -0530\n"
        "\n"
        "Initial snapshot\n";
    EXPECT_EQ(*encoded, encoded_commit_bytes(expected_payload));
}

TEST(CommitTest, DecodesCommitWithoutChangingFields) {
    auto expected = make_commit();
    expected.parents = {
        object_id_from_hex(
            "33333333333333333333333333333333"
            "33333333333333333333333333333333"
        ),
    };
    const auto encoded = hyper::encode_commit(expected);
    ASSERT_TRUE(encoded.has_value());

    const auto actual = hyper::decode_commit(*encoded);

    ASSERT_TRUE(actual.has_value());
    EXPECT_EQ(actual->tree, expected.tree);
    EXPECT_EQ(actual->parents, expected.parents);
    expect_same_signature(actual->author, expected.author);
    expect_same_signature(actual->committer, expected.committer);
    EXPECT_EQ(actual->message, expected.message);
}

TEST(CommitTest, EncodesEmptyMessage) {
    auto commit = make_commit();
    commit.message.clear();

    const auto encoded = hyper::encode_commit(commit);

    ASSERT_TRUE(encoded.has_value());
    const auto decoded = hyper::decode_commit(*encoded);
    ASSERT_TRUE(decoded.has_value());
    EXPECT_TRUE(decoded->message.empty());
}

TEST(CommitTest, RejectsInvalidSignaturesAndTimeZones) {
    const auto valid = make_commit();
    const std::array invalid_commits{
        hyper::Commit{
            .tree = valid.tree,
            .author = make_signature(
                "Ada\nLovelace",
                "ada@example.com",
                1,
                0
            ),
            .committer = valid.committer,
            .message = valid.message,
        },
        hyper::Commit{
            .tree = valid.tree,
            .author = valid.author,
            .committer = make_signature(
                "Grace Hopper",
                "grace@example.com\n",
                1,
                0
            ),
            .message = valid.message,
        },
        hyper::Commit{
            .tree = valid.tree,
            .author = make_signature(
                "Ada Lovelace",
                "ada@example.com",
                1,
                24 * 60
            ),
            .committer = valid.committer,
            .message = valid.message,
        },
    };

    for (const auto& commit : invalid_commits) {
        EXPECT_FALSE(hyper::encode_commit(commit).has_value());
    }
}

TEST(CommitTest, RejectsMalformedAndNonCanonicalEncodedCommit) {
    const std::vector<std::byte> non_canonical_size{
        std::byte{'c'},
        std::byte{'o'},
        std::byte{'m'},
        std::byte{'m'},
        std::byte{'i'},
        std::byte{'t'},
        std::byte{' '},
        std::byte{'0'},
        std::byte{'0'},
        std::byte{0},
    };
    EXPECT_FALSE(hyper::decode_commit(non_canonical_size).has_value());

    const auto valid = make_commit();
    const auto valid_encoded = hyper::encode_commit(valid);
    ASSERT_TRUE(valid_encoded.has_value());

    auto wrong_type = *valid_encoded;
    wrong_type[0] = std::byte{'t'};
    EXPECT_FALSE(hyper::decode_commit(wrong_type).has_value());

    const auto malformed_payload =
        "tree not-an-object-id\n"
        "author Ada Lovelace <ada@example.com> 1700000000 +0800\n"
        "committer Grace Hopper <grace@example.com> 1700000001 -0530\n"
        "\n"
        "message";
    EXPECT_FALSE(hyper::decode_commit(
        encoded_commit_bytes(malformed_payload)
    ).has_value());

    const auto non_canonical_timestamp_payload =
        "tree 00112233445566778899aabbccddeeff"
        "0123456789abcdef0123456789abcdef\n"
        "author Ada Lovelace <ada@example.com> 01700000000 +0800\n"
        "committer Grace Hopper <grace@example.com> 1700000001 -0530\n"
        "\n"
        "message";
    EXPECT_FALSE(hyper::decode_commit(
        encoded_commit_bytes(non_canonical_timestamp_payload)
    ).has_value());
}

TEST(CommitTest, WritesAndReadsCommitThroughObjectStore) {
    TemporaryObjectStore store;
    const hyper::ObjectStore object_store{store.path()};
    auto expected = make_commit();
    expected.parents = {
        object_id_from_hex(
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
        ),
    };

    const auto object_id = hyper::write_commit(object_store, expected);

    ASSERT_TRUE(object_id.has_value());
    const auto actual = hyper::read_commit(object_store, *object_id);
    ASSERT_TRUE(actual.has_value());
    EXPECT_EQ(actual->tree, expected.tree);
    EXPECT_EQ(actual->parents, expected.parents);
    expect_same_signature(actual->author, expected.author);
    expect_same_signature(actual->committer, expected.committer);
    EXPECT_EQ(actual->message, expected.message);
}

TEST(CommitTest, ReadingMissingCommitFails) {
    TemporaryObjectStore store;
    const hyper::ObjectStore object_store{store.path()};
    const auto missing_id = object_id_from_hex(
        "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
        "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
    );

    EXPECT_FALSE(hyper::read_commit(object_store, missing_id).has_value());
}

TEST(CommitTest, RejectsStoredObjectThatIsNotAnEncodedCommit) {
    TemporaryObjectStore store;
    const hyper::ObjectStore object_store{store.path()};
    const auto non_commit = std::vector<std::byte>{
        std::byte{'b'},
        std::byte{'l'},
        std::byte{'o'},
        std::byte{'b'},
        std::byte{' '},
        std::byte{'0'},
        std::byte{0},
    };
    const auto object_id = object_store.write(non_commit);

    ASSERT_TRUE(object_id.has_value());
    EXPECT_FALSE(hyper::read_commit(object_store, *object_id).has_value());
}
