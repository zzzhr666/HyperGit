#pragma once
#include <cstddef>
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

    inline constexpr std::string_view CommitTreeField = "tree ";
    inline constexpr std::string_view CommitParentField = "parent ";
    inline constexpr std::string_view CommitAuthorField = "author ";
    inline constexpr std::string_view CommitCommitterField = "committer ";

    std::string format_offset_hhmm(std::int32_t offset_minutes);

    std::optional<std::vector<std::byte>> encode_commit(const Commit& commit);

    std::optional<Commit> decode_commit(std::span<const std::byte> payload);

    std::optional<ObjectId> write_commit(const ObjectStore& object_store, const Commit& commit);

    std::optional<Commit> read_commit(const ObjectStore& object_store, const ObjectId& object_id);
}
