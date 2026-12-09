#include "commit.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <format>

#include "serialization/binary_reader.hpp"
#include "serialization/binary_writer.hpp"
#include "storage/object_store.hpp"

namespace {
    bool contains(const std::string_view s, std::string_view target) {
        return s.find(target) != std::string::npos;
    }

    bool is_valid_text(const std::string_view email) {
        return !contains(email, "\n") && !contains(email, "\r") && !contains(email, "<") && !contains(email, ">");
    }

    bool is_valid_offset_minutes(const std::int32_t minutes) {
        return minutes >= -1439 && minutes <= 1439;
    }

    bool is_valid_commit_signature(const hyper::CommitSignature& signature) {
        return !signature.email.empty() && is_valid_text(signature.name) && is_valid_text(signature.email) &&
            is_valid_offset_minutes(signature.utc_offset_minutes);
    }

    bool is_valid_commit(const hyper::Commit& commit) {
        return is_valid_commit_signature(commit.author) && is_valid_commit_signature(commit.committer);
    }

    std::string bytes_to_string(const std::span<const std::byte> bytes) {
        std::string result;
        result.reserve(bytes.size());
        for (const auto byte : bytes) {
            result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
        }
        return result;
    }

    std::optional<std::string> read_line(hyper::BinaryReader& reader) {
        const auto bytes = reader.read_until(std::byte{'\n'});
        if (!bytes.has_value()) {
            return std::nullopt;
        }
        return bytes_to_string(bytes.value());
    }

    template <std::size_t N>
    bool read_expected(hyper::BinaryReader& reader, const std::array<std::byte, N>& expected) {
        const auto actual = reader.read_bytes(expected.size());
        return actual.has_value() && std::equal(actual->begin(), actual->end(), expected.begin(), expected.end());
    }

    template <std::size_t N>
    bool next_is(const hyper::BinaryReader& reader, const std::array<std::byte, N>& expected) {
        const auto actual = reader.peek_until(std::byte{' '});
        return actual.has_value() && actual->size() == expected.size() &&
            std::equal(actual->begin(), actual->end(), expected.begin(), expected.end());
    }

    std::optional<std::size_t> parse_payload_size(const std::string_view text) {
        if (text.empty() || (text.size() > 1 && text.front() == '0')) {
            return std::nullopt;
        }

        std::size_t value{};
        const auto [end, error] = std::from_chars(
            text.data(),
            text.data() + text.size(),
            value
        );
        if (error != std::errc{} || end != text.data() + text.size()) {
            return std::nullopt;
        }
        return value;
    }

    std::optional<std::int32_t> parse_utc_offset(const std::string_view text) {
        if (text.size() != 5 || (text.front() != '+' && text.front() != '-')) {
            return std::nullopt;
        }

        int hours{};
        int minutes{};
        const auto [hour_end, hour_error] = std::from_chars(
            text.data() + 1, text.data() + 3, hours
        );
        if (hour_error != std::errc{} || hour_end != text.data() + 3) {
            return std::nullopt;
        }
        const auto [minute_end, minute_error] = std::from_chars(
            text.data() + 3, text.data() + 5, minutes
        );
        if (minute_error != std::errc{} || minute_end != text.data() + 5 || minutes >= 60) {
            return std::nullopt;
        }

        const auto offset = hours * 60 + minutes;
        if (!is_valid_offset_minutes(offset) ||
            (offset == 0 && text.front() == '-')) {
            return std::nullopt;
        }
        return text.front() == '-' ? -offset : offset;
    }

    std::string format_offset_hhmm(const std::int32_t offset_minutes) {
        char sign = offset_minutes < 0 ? '-' : '+';
        const int abs = std::abs(offset_minutes);
        int hour = abs / 60;
        int min = abs % 60;
        return std::format("{}{:02d}{:02d}", sign, hour, min);
    }

    std::optional<hyper::ObjectId> parse_object_id(const std::string_view text) {
        const auto object_id = hyper::ObjectId::from_hex(text);
        if (!object_id.has_value() || object_id->to_hex() != text) {
            return std::nullopt;
        }
        return object_id;
    }

    void encode_commit_signature(hyper::BinaryWriter& writer, const hyper::CommitSignature& signature) {
        std::array<char, 64> buffer;
        auto [ptr,_] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), signature.timestamp);
        const std::string_view timestamp{buffer.data(), ptr};
        std::string res;
        res.append(signature.name).append(" <").append(signature.email).append("> ").append(timestamp).append(" ").
            append(format_offset_hhmm(signature.utc_offset_minutes)).append("\n");
        writer.write_bytes(std::span{reinterpret_cast<const std::byte*>(res.data()), res.size()});
    }

    std::optional<hyper::CommitSignature> parse_commit_signature(const std::string_view text) {
        const auto offset_separator = text.rfind(' ');
        if (offset_separator == std::string_view::npos || offset_separator == 0) {
            return std::nullopt;
        }
        const auto timestamp_separator = text.rfind(' ', offset_separator - 1);
        if (timestamp_separator == std::string_view::npos) {
            return std::nullopt;
        }

        const auto identity = text.substr(0, timestamp_separator);
        const auto email_begin = identity.rfind(" <");
        if (email_begin == std::string_view::npos || identity.back() != '>') {
            return std::nullopt;
        }

        hyper::CommitSignature signature{
            .name = std::string{identity.substr(0, email_begin)},
            .email = std::string{
                identity.substr(email_begin + 2, identity.size() - email_begin - 3)
            },
        };
        const auto timestamp = text.substr(
            timestamp_separator + 1,
            offset_separator - timestamp_separator - 1
        );

        const auto [timestamp_end, timestamp_error] = std::from_chars(
            timestamp.data(),
            timestamp.data() + timestamp.size(),
            signature.timestamp
        );
        if (timestamp.empty() || timestamp_error != std::errc{} ||
            timestamp_end != timestamp.data() + timestamp.size()) {
            return std::nullopt;
        }

        if (timestamp != std::to_string(signature.timestamp)) {
            return std::nullopt;
        }

        const auto offset = parse_utc_offset(text.substr(offset_separator + 1));
        if (!offset.has_value()) {
            return std::nullopt;
        }
        signature.utc_offset_minutes = offset.value();

        if (!is_valid_commit_signature(signature)) {
            return std::nullopt;
        }
        return signature;
    }
}

std::optional<std::vector<std::byte>> hyper::encode_commit(const Commit& commit) {
    if (!is_valid_commit(commit)) {
        return std::nullopt;
    }
    BinaryWriter payload_writer;
    payload_writer.write_bytes(CommitTreeHead);
    const auto tree_hex = commit.tree.to_hex().append("\n");
    payload_writer.write_bytes(std::span{reinterpret_cast<const std::byte*>(tree_hex.data()), tree_hex.size()});
    for (const auto& parent : commit.parents) {
        payload_writer.write_bytes(ParentHead);
        auto hex = parent.to_hex();
        hex.push_back('\n');
        payload_writer.write_bytes(std::span{reinterpret_cast<const std::byte*>(hex.data()), hex.size()});
    }
    payload_writer.write_bytes(AuthorHead);
    encode_commit_signature(payload_writer, commit.author);

    payload_writer.write_bytes(CommitterHead);
    encode_commit_signature(payload_writer, commit.committer);

    payload_writer.write_bytes(std::array{std::byte{'\n'}});
    payload_writer.write_bytes(std::span{reinterpret_cast<const std::byte*>(commit.message.data()), commit.message.size()});

    auto payload_size = payload_writer.size();
    auto str_payload_size = std::to_string(payload_size);

    BinaryWriter result_writer;
    result_writer.write_bytes(CommitHead);
    str_payload_size.push_back('\0');
    result_writer.write_bytes(std::span{reinterpret_cast<const std::byte*>(str_payload_size.data()), str_payload_size.size()});
    result_writer.write_bytes(payload_writer.bytes());
    const auto result = result_writer.bytes();
    return std::vector<std::byte>{result.begin(), result.end()};
}

std::optional<hyper::Commit> hyper::decode_commit(std::span<const std::byte> encoded) {
    BinaryReader reader{encoded};
    if (!read_expected(reader, CommitHead)) {
        return std::nullopt;
    }

    const auto payload_size_text = reader.read_until(std::byte{'\0'});
    if (!payload_size_text.has_value()) {
        return std::nullopt;
    }
    const auto payload_size = parse_payload_size(bytes_to_string(payload_size_text.value()));
    if (!payload_size.has_value()) {
        return std::nullopt;
    }

    const auto payload = reader.read_bytes(payload_size.value());
    if (!payload.has_value() || !reader.empty()) {
        return std::nullopt;
    }
    BinaryReader payload_reader{payload.value()};

    if (!read_expected(payload_reader, CommitTreeHead)) {
        return std::nullopt;
    }
    const auto tree_id_text = read_line(payload_reader);
    if (!tree_id_text.has_value()) {
        return std::nullopt;
    }
    const auto tree = parse_object_id(tree_id_text.value());
    if (!tree.has_value()) {
        return std::nullopt;
    }

    std::vector<ObjectId> parents;
    while (next_is(payload_reader, ParentHead)) {
        if (!read_expected(payload_reader, ParentHead)) {
            return std::nullopt;
        }
        const auto parent_text = read_line(payload_reader);
        if (!parent_text.has_value()) {
            return std::nullopt;
        }
        const auto parent = parse_object_id(parent_text.value());
        if (!parent.has_value()) {
            return std::nullopt;
        }
        parents.push_back(*parent);
    }

    if (!read_expected(payload_reader, AuthorHead)) {
        return std::nullopt;
    }
    const auto author_line = read_line(payload_reader);
    if (!author_line.has_value()) {
        return std::nullopt;
    }
    const auto author = parse_commit_signature(author_line.value());
    if (!author.has_value()) {
        return std::nullopt;
    }

    if (!read_expected(payload_reader, CommitterHead)) {
        return std::nullopt;
    }
    const auto committer_line = read_line(payload_reader);
    if (!committer_line.has_value()) {
        return std::nullopt;
    }
    const auto committer = parse_commit_signature(committer_line.value());
    if (!committer.has_value()) {
        return std::nullopt;
    }

    const auto separator = read_line(payload_reader);
    if (!separator.has_value() || !separator->empty()) {
        return std::nullopt;
    }

    const auto message = bytes_to_string(payload_reader.read_all());
    return Commit{
        .tree = *tree,
        .parents = std::move(parents),
        .author = author.value(),
        .committer = committer.value(),
        .message = message,
    };
}

std::optional<hyper::ObjectId> hyper::write_commit(const ObjectStore& object_store, const Commit& commit) {
    auto encoded = encode_commit(commit);
    if (!encoded.has_value()) {
        return std::nullopt;
    }
    return object_store.write(encoded.value());
}

std::optional<hyper::Commit> hyper::read_commit(const ObjectStore& object_store, const ObjectId& object_id) {
    auto bytes = object_store.read(object_id);
    if (!bytes.has_value()) {
        return std::nullopt;
    }
    return decode_commit(bytes.value());
}
