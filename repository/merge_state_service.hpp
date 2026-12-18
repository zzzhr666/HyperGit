#pragma once
#include <optional>

#include "object/object_id.hpp"

namespace hyper {
    struct Repository;

    std::optional<ObjectId> read_merge_head(const Repository& repository);

    bool write_merge_head(const Repository& repository, const ObjectId& target);

    bool clear_merge_head(const Repository& repository);
}
