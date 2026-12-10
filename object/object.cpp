#include "object.hpp"

#include <algorithm>
#include <charconv>
#include <string>
#include <string_view>

namespace {
    std::optional<hyper::ObjectType> parse_object_type(const std::string_view type) {
        if (type == hyper::BlobObjectTypeName) {
            return hyper::ObjectType::Blob;
        }
        if (type == hyper::TreeObjectTypeName) {
            return hyper::ObjectType::Tree;
        }
        if (type == hyper::CommitObjectTypeName) {
            return hyper::ObjectType::Commit;
        }
        return std::nullopt;
    }

    std::optional<std::size_t> parse_size(const std::string_view text) {
        if (text.empty()) {
            return std::nullopt;
        }

        std::size_t size{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), size);
        if (error != std::errc{} || end != text.data() + text.size() || std::to_string(size) != text) {
            return std::nullopt;
        }
        return size;
    }
}

std::vector<std::byte> hyper::encode_object(const ObjectType type, const std::span<const std::byte> payload) {
    const auto type_name = object_type_name(type);
    const auto payload_size = std::to_string(payload.size());

    std::vector<std::byte> encoded;
    encoded.reserve(type_name.size() + 1 + payload_size.size() + 1 + payload.size());
    const auto append_text = [&encoded](const std::string_view text) {
        const auto* begin = reinterpret_cast<const std::byte*>(text.data());
        encoded.insert(encoded.end(), begin, begin + text.size());
    };
    append_text(type_name);
    encoded.emplace_back(std::byte{' '});
    append_text(payload_size);
    encoded.emplace_back(std::byte{'\0'});
    encoded.insert(encoded.end(), payload.begin(), payload.end());
    return encoded;
}

std::optional<hyper::ObjectView> hyper::parse_object(std::span<const std::byte> encoded) {
    const auto header_end = std::ranges::find(encoded, std::byte{'\0'});
    if (header_end == encoded.end()) {
        return std::nullopt;
    }

    const auto header_size = static_cast<std::size_t>(
        std::distance(encoded.begin(), header_end)
    );
    const auto header = std::string_view{
        reinterpret_cast<const char*>(encoded.data()),
        header_size,
    };
    const auto separator = header.find(' ');
    if (separator == std::string_view::npos) {
        return std::nullopt;
    }

    const auto type = parse_object_type(header.substr(0, separator));
    if (!type.has_value()) {
        return std::nullopt;
    }
    const auto payload_size = parse_size(header.substr(separator + 1));
    if (!payload_size.has_value()) {
        return std::nullopt;
    }

    const auto payload = encoded.subspan(header_size + 1);
    if (payload.size() != payload_size.value()) {
        return std::nullopt;
    }
    return ObjectView{
        .type = type.value(),
        .payload = payload,
    };
}
