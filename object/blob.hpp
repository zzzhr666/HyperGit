#pragma once
#include <array>
#include <vector>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>

#include "object/object_id.hpp"
#include "storage/object_store.hpp"

namespace hyper {
    constexpr std::array<std::byte,5> BlobHead {
        {std::byte{'b'},std::byte{'l'},std::byte{'o'},std::byte{'b'},std::byte{' '}},
    };
    std::vector<std::byte>encode_blob(std::span<const std::byte> content);

    std::optional<std::vector<std::byte>> decode_blob(std::span<const std::byte> content);

    std::optional<ObjectId> calculate_blob_id(std::span<const std::byte> content);

    std::optional<ObjectId> write_blob(const ObjectStore& object_store, std::span<const std::byte> content);

    std::optional<std::vector<std::byte>> read_blob(const ObjectStore& object_store, const ObjectId& object_id);

    std::optional<ObjectId> write_blob_from_file(const ObjectStore& object_store, const std::filesystem::path& file_path);

    std::optional<ObjectId> calculate_blob_id_from_file(const std::filesystem::path& file_path);

}
