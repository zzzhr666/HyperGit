#pragma once
#include "object/commit.hpp"
#include "object/object_id.hpp"

namespace hyper {
    struct Repository;

    struct CommitRecord {
        ObjectId id;
        Commit commit;
    };

    enum class HistoryOrder : std::uint8_t {
        NewestFirst,
        OldestFirst,
    };

    std::optional<std::vector<CommitRecord>>read_history_from_head(const Repository& repository, HistoryOrder order = HistoryOrder::NewestFirst);
}
