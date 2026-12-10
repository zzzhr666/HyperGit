#include "object/object.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <string_view>
#include <vector>

namespace {

using namespace std::literals;

std::vector<std::byte> bytes_of(const std::string_view text) {
    std::vector<std::byte> bytes;
    bytes.reserve(text.size());
    for (const auto character : text) {
        bytes.emplace_back(static_cast<std::byte>(character));
    }
    return bytes;
}

} // namespace

TEST(ObjectTest, ParsesKnownObjectTypesAndExposesPayload) {
    struct TestCase {
        hyper::ObjectType type;
        std::string_view encoded;
        std::string_view payload;
    };
    constexpr std::array cases = {
        TestCase{
            .type = hyper::ObjectType::Blob,
            .encoded = "blob 3\0abc"sv,
            .payload = "abc",
        },
        TestCase{
            .type = hyper::ObjectType::Tree,
            .encoded = "tree 0\0"sv,
            .payload = "",
        },
        TestCase{
            .type = hyper::ObjectType::Commit,
            .encoded = "commit 5\0hello"sv,
            .payload = "hello",
        },
    };

    for (const auto& test_case : cases) {
        const auto encoded = bytes_of(test_case.encoded);
        const auto object = hyper::parse_object(encoded);

        ASSERT_TRUE(object.has_value());
        EXPECT_EQ(object->type, test_case.type);
        EXPECT_EQ(
            std::vector<std::byte>(
                object->payload.begin(),
                object->payload.end()
            ),
            bytes_of(test_case.payload)
        );
    }
}

TEST(ObjectTest, EncodesCommonHeaderFromObjectTypeAndPayload) {
    struct TestCase {
        hyper::ObjectType type;
        std::string_view expected;
    };
    constexpr std::array cases = {
        TestCase{
            .type = hyper::ObjectType::Blob,
            .expected = "blob 3\0abc"sv,
        },
        TestCase{
            .type = hyper::ObjectType::Tree,
            .expected = "tree 3\0abc"sv,
        },
        TestCase{
            .type = hyper::ObjectType::Commit,
            .expected = "commit 3\0abc"sv,
        },
    };
    const auto payload = bytes_of("abc");

    for (const auto& test_case : cases) {
        EXPECT_EQ(
            hyper::encode_object(test_case.type, payload),
            bytes_of(test_case.expected)
        );
    }
}

TEST(ObjectTest, RejectsUnknownMalformedAndNonCanonicalHeaders) {
    constexpr std::array invalid_encodings = {
        "tag 0\0"sv,
        "blob3\0abc"sv,
        "blob \0"sv,
        "blob 03\0abc"sv,
        "blob -1\0"sv,
        "blob 3abc"sv,
        "blob 2\0abc"sv,
        "tree 1\0"sv,
    };

    for (const auto encoded_text : invalid_encodings) {
        const auto encoded = bytes_of(encoded_text);
        EXPECT_FALSE(hyper::parse_object(encoded).has_value())
            << encoded_text;
    }
}

TEST(ObjectTest, PayloadIsAViewIntoTheEncodedObject) {
    auto encoded = bytes_of("blob 3\0abc"sv);
    const auto object = hyper::parse_object(encoded);

    ASSERT_TRUE(object.has_value());
    encoded.back() = std::byte{'z'};
    ASSERT_EQ(object->payload.size(), 3U);
    EXPECT_EQ(object->payload.back(), std::byte{'z'});
}
