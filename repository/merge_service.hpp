#pragma once
#include <cstdint>


namespace hyper {
    class ObjectId;
    struct Repository;

    enum class MergeResult:std::uint8_t {
        AlreadyUpToDate,
        FastForward,
        ThreeWayMergeRequired,
        ThreeWayMergePrepared,
        UnrelatedHistory,
        MultipleMergeBase,
        Failed,
    };

    MergeResult merge_into_current_branch(const Repository& repository, const ObjectId& target);
}
