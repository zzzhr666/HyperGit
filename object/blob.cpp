#include "object/blob.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

#include "storage/object_store.hpp"
#include "crypto/sha256.hpp"


std::vector<std::byte> hyper::encode_blob(std::span<const std::byte> content) {
    const auto content_size = content.size();
    const auto content_size_str = std::to_string(content_size);
    const std::size_t total_size = BlobHead.size() + content_size_str.size() + 1 + content_size;
    std::vector<std::byte> blob(total_size);
    auto it = std::ranges::copy(BlobHead, blob.begin()).out;
    it = std::ranges::transform(content_size_str, it, [](char c) {
        return static_cast<std::byte>(c);
    }).out;
    *it++ = std::byte{'\0'};
    std::ranges::copy(content, it);
    return blob;
}

std::optional<std::vector<std::byte>> hyper::decode_blob(std::span<const std::byte> content) {
    const auto null_it = std::ranges::find(content, std::byte{'\0'});
    if (null_it == content.end()) {
        return std::nullopt;
    }
    const auto header_len = static_cast<std::size_t>(null_it - content.begin());
    if (header_len <= BlobHead.size()) {
        return std::nullopt;
    }
    auto header = std::span(content.data(), header_len);
    for (std::size_t i = 0; i < BlobHead.size(); i++) {
        if (header[i] != BlobHead[i]) {
            return std::nullopt;
        }
    }
    header = std::span(header.begin() + BlobHead.size(), header.end());
    std::size_t bytes_size{};
    if (auto [ptr,ec] = std::from_chars(reinterpret_cast<const char*>(header.data()), reinterpret_cast<const char*>(header.data() + header.size()), bytes_size); ec != std::errc{}
        || ptr != reinterpret_cast<const char*>(header.data() + header.size())) {
        return std::nullopt;
    }
    auto actual_content = content.subspan(header_len + 1);
    if (actual_content.size() != bytes_size) {
        return std::nullopt;
    }
    return std::vector(actual_content.begin(), actual_content.end());
}

std::optional<hyper::ObjectId> hyper::calculate_blob_id(std::span<const std::byte> content) {
    auto blob_content = encode_blob(content);
    auto blob_sha256 = sha256::calculate_sha256(blob_content);
    if (!blob_sha256.has_value()) {
        return std::nullopt;
    }
    return ObjectId::from_digest(blob_sha256.value());
}

std::optional<hyper::ObjectId> hyper::write_blob(const ObjectStore& object_store, const std::span<const std::byte> content) {
    return object_store.write(encode_blob(content));
}

std::optional<std::vector<std::byte>> hyper::read_blob(const ObjectStore& object_store, const ObjectId& object_id) {
    auto blob_content = object_store.read(object_id);
    if (!blob_content.has_value()) {
        return std::nullopt;
    }
    const auto blob_content_view = std::span(blob_content.value());
    return decode_blob(blob_content_view);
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
