#pragma once
#include <vector>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>

#include "object/object_id.hpp"
#include "object/object.hpp"
#include "storage/object_store.hpp"

namespace hyper {
    std::optional<ObjectId> calculate_blob_id(std::span<const std::byte> content);

    std::optional<ObjectId> write_blob(const ObjectStore& object_store, std::span<const std::byte> content);

    std::optional<std::vector<std::byte>> read_blob(const ObjectStore& object_store, const ObjectId& object_id);

    std::optional<ObjectId> write_blob_from_file(const ObjectStore& object_store, const std::filesystem::path& file_path);

    std::optional<ObjectId> calculate_blob_id_from_file(const std::filesystem::path& file_path);

}
