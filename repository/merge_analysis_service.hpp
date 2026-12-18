#pragma once
#include <cstdint>
#include <optional>

#include "object/object_id.hpp"

namespace hyper {
    class ObjectStore;

    enum class MergeAnalysisKind : std::uint8_t {
        AlreadyUpToDate,
        FastForward,
        ThreeWayMerge,
        UnrelatedHistories,
        MultipleMergeBases,
    };

    struct MergeAnalysis {
        MergeAnalysisKind kind;
        std::optional<ObjectId> merge_base;
    };

    std::optional<MergeAnalysis> analyze_merge(const ObjectStore& object_store, const ObjectId& ours, const ObjectId& theirs);
}
