#include "object/object_id.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <vector>

TEST(ObjectIdTest, CreatesObjectIdFromExactlyThirtyTwoDigestBytes) {
    const std::array<std::byte, 32> digest{
        std::byte{0x00}, std::byte{0x01}, std::byte{0x02}, std::byte{0x03},
    };

    const auto object_id = hyper::ObjectId::from_digest(digest);

    ASSERT_TRUE(object_id.has_value());
    EXPECT_EQ(object_id->data(), digest);
}

TEST(ObjectIdTest, RejectsDigestWithLengthOtherThanThirtyTwoBytes) {
    const std::vector<std::byte> short_digest(31);
    const std::vector<std::byte> long_digest(33);

    EXPECT_FALSE(hyper::ObjectId::from_digest(short_digest).has_value());
    EXPECT_FALSE(hyper::ObjectId::from_digest(long_digest).has_value());
}
