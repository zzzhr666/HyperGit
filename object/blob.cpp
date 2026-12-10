#include "object/blob.hpp"

#include <fstream>
#include <limits>
#include <string>
#include <vector>

#include "crypto/sha256.hpp"
#include "storage/object_store.hpp"

std::optional<hyper::ObjectId> hyper::calculate_blob_id(const std::span<const std::byte> content) {
    const auto encoded = encode_object(ObjectType::Blob, content);
    auto blob_sha256 = sha256::calculate_sha256(encoded);
    if (!blob_sha256.has_value()) {
        return std::nullopt;
    }
    return ObjectId::from_digest(blob_sha256.value());
}

std::optional<hyper::ObjectId> hyper::write_blob(const ObjectStore& object_store, const std::span<const std::byte> content) {
    return object_store.write(encode_object(ObjectType::Blob, content));
}

std::optional<std::vector<std::byte>> hyper::read_blob(const ObjectStore& object_store, const ObjectId& object_id) {
    const auto encoded = object_store.read(object_id);
    if (!encoded.has_value()) {
        return std::nullopt;
    }
    const auto object = parse_object(encoded.value());
    if (!object.has_value() || object.value().type != ObjectType::Blob) {
        return std::nullopt;
    }
    const auto payload = object.value().payload;
    return std::vector<std::byte>{payload.begin(), payload.end()};
}

std::optional<hyper::ObjectId> hyper::write_blob_from_file(const ObjectStore& object_store, const std::filesystem::path& file_path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file_path, ec) || ec) {
        return std::nullopt;
    }
    const auto file_size = std::filesystem::file_size(file_path, ec);
    if (ec || file_size > std::numeric_limits<std::size_t>::max() || file_size > std::numeric_limits<std::streamsize>::max()) {
        return std::nullopt;
    }

    const auto buffer_size = static_cast<std::size_t>(file_size);
    const auto read_size = static_cast<std::streamsize>(file_size);
    std::ifstream in(file_path, std::ios::binary);
    if (!in.is_open()) {
        return std::nullopt;
    }
    std::vector<std::byte> content(buffer_size);
    if (read_size != 0) {
        in.read(reinterpret_cast<char*>(content.data()), read_size);
    }
    if (in.bad() || in.gcount() != read_size) {
        return std::nullopt;
    }
    return write_blob(object_store, content);
}

std::optional<hyper::ObjectId> hyper::calculate_blob_id_from_file(const std::filesystem::path& file_path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file_path, ec) || ec) {
        return std::nullopt;
    }
    const auto file_size = std::filesystem::file_size(file_path, ec);
    if (ec || file_size > std::numeric_limits<std::size_t>::max() || file_size > std::numeric_limits<std::streamsize>::max()) {
        return std::nullopt;
    }
    std::ifstream file(file_path, std::ios::binary);
    if (!file.is_open()) {
        return std::nullopt;
    }
    std::string content;
    content.resize(file_size);
    file.read(content.data(), file_size);
    if (!file.good()) {
        return std::nullopt;
    }
    return calculate_blob_id(std::span{reinterpret_cast<const std::byte*>(content.data()), content.size()});
}
