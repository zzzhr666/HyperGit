#pragma once
#include <optional>
#include <string_view>

#include "object/object_id.hpp"


namespace hyper {
    struct CommitSignature;
    struct Repository;
    std::optional<ObjectId> create_commit_from_index(const Repository& repository, std::string_view message, CommitSignature author, CommitSignature committer, std::span<const ObjectId> additional_parents={});
}
