#pragma once
#include <filesystem>
#include <optional>
#include <string_view>

#include "object/object_id.hpp"

namespace hyper {
    struct ReferenceValue {
        std::optional<ObjectId> object_id;
    };

    class ReferenceStore {
    public:
        explicit ReferenceStore(std::filesystem::path metadata_dir);

        std::optional<std::filesystem::path> read_head() const;

        std::optional<ReferenceValue> read(const std::filesystem::path& reference_path) const;

        bool update(const std::filesystem::path& reference_path, const ObjectId& object_id) const;

        bool write_head(const std::filesystem::path& reference_path) const;

    private:
        std::filesystem::path metadata_dir_;
    };

}
