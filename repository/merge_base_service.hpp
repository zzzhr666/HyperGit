#pragma once
#include <cstdint>
#include <optional>

#include "object/object_id.hpp"

namespace hyper {
    class ObjectStore;

    enum class MergeBaseKind : std::uint8_t {
        Unique,
        Unrelated,
        Multiple,
    };

    struct MergeBaseResult {
        MergeBaseKind kind;
        std::optional<ObjectId> base;
    };

    std::optional<MergeBaseResult> find_merge_base(const ObjectStore& object_store, const ObjectId& ours, const ObjectId& theirs);
}
