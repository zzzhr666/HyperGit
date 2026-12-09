#pragma once
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

#include "object/object_id.hpp"

namespace hyper {
    namespace fs = std::filesystem;

    class ObjectStore {
    public:
        explicit ObjectStore(fs::path objects_root);

        [[nodiscard]] fs::path path_for(const ObjectId& object_id) const;

        std::optional<ObjectId> write(std::span<const std::byte> encoded_object) const;

        std::optional<std::vector<std::byte>> read(const ObjectId& object_id) const;

    private:
        fs::path objects_root_;
    };

}
