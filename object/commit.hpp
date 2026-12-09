#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "object_id.hpp"
#include "storage/object_store.hpp"


namespace hyper {
    struct CommitSignature {
        std::string name;
        std::string email;
        std::int64_t timestamp;
        std::int32_t utc_offset_minutes; //相对于时区的偏移
    };

    struct Commit {
        ObjectId tree;
        std::vector<ObjectId> parents;
        CommitSignature author;
        CommitSignature committer;
        std::string message;
    };

    constexpr std::array CommitTreeHead{
        std::byte{'t'}, std::byte{'r'}, std::byte{'e'}, std::byte{'e'}, std::byte{' '}
    };
    constexpr std::array CommitHead{
        std::byte{'c'}, std::byte{'o'}, std::byte{'m'}, std::byte{'m'}, std::byte{'i'}, std::byte{'t'}, std::byte{' '}
    };
    constexpr std::array ParentHead{
        std::byte{'p'}, std::byte{'a'}, std::byte{'r'}, std::byte{'e'}, std::byte{'n'}, std::byte{'t'}, std::byte{' '}
    };
    constexpr std::array AuthorHead{
        std::byte{'a'}, std::byte{'u'}, std::byte{'t'}, std::byte{'h'}, std::byte{'o'}, std::byte{'r'}, std::byte{' '}
    };
    constexpr std::array CommitterHead{
        std::byte{'c'}, std::byte{'o'}, std::byte{'m'}, std::byte{'m'}, std::byte{'i'}, std::byte{'t'}, std::byte{'t'}, std::byte{'e'}, std::byte{'r'}, std::byte{' '}
    };

    std::string format_offset_hhmm(std::int32_t offset_minutes);

    std::optional<std::vector<std::byte>> encode_commit(const Commit& commit);

    std::optional<Commit> decode_commit(std::span<const std::byte> encoded);

    std::optional<ObjectId> write_commit(const ObjectStore& object_store, const Commit& commit);

    std::optional<Commit> read_commit(const ObjectStore& object_store, const ObjectId& object_id);
}
