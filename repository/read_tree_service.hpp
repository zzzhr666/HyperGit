#pragma once

namespace hyper {
    class ObjectId;
    struct Repository;

    bool replace_index_from_tree(const Repository& repository, const ObjectId& root_tree);
}
