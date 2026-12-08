//
// Created by david on 11/27/26.
//

#include "Stream.h"

#include <algorithm>
#include <chrono>
#include <expected>
#include <iostream>

std::vector<RespValue> build_resp_stream(const std::string& stream_key, const std::vector<const Entry*>& entries) {
    std::vector<RespValue> result {};

    std::vector<RespValue> entries_vec{};

    if (entries.empty()) {
        return {RespValue{stream_key}};
    }

    for (const auto& entry : entries) {
        std::vector<RespValue> fields_vec{};

        for (const auto& [k, v] : entry->fields) {
            fields_vec.push_back(RespValue{k});
            fields_vec.push_back(RespValue{variant_to_string(v)});
        }

        std::vector<RespValue> entry_vec{};
        entry_vec.push_back(RespValue{entry->id.to_string()});
        entry_vec.push_back(RespValue{std::move(fields_vec)});

        entries_vec.push_back(RespValue{std::move(entry_vec)});
    }

    result.push_back(RespValue{stream_key});
    result.push_back(RespValue{std::move(entries_vec)});

    return result;
}

bool Stream::append(StreamId id, std::vector<Field> fields) {
    if (!chunks_.empty() && id <= chunks_.back().first_id) {
        return false;
    }

    if (chunks_.empty() || chunks_.back().chunk->is_full()) {
        auto new_chunk = std::make_unique<Chunk>();
        new_chunk->entries.emplace_back(id, std::move(fields));
        chunks_.push_back(ChunkMeta{
            .first_id = id,
            .last_id = id,
            .chunk = std::move(new_chunk)
        });
        return true;
    }

    auto &tail = chunks_.back();
    tail.chunk->entries.emplace_back(id, std::move(fields));
    tail.last_id = id;

    return true;
}

std::vector<const Entry*> Stream::range(StreamId start_id, StreamId stop_id, bool inclusive) {
    std::vector<const Entry*> result;

    if (chunks_.empty() || start_id > stop_id) {
        return result;
    }

    std::cout << "start id: " << start_id.to_string() << std::endl;

    // 1. Binary search for the first chunk that could contain start_id (last_id >= start_id)
    auto chunk_it = std::lower_bound(
        chunks_.begin(), chunks_.end(), start_id,
        [inclusive](const ChunkMeta& meta, StreamId id) {
            return inclusive ? meta.last_id < id : meta.last_id <= id;
        }
    );


    // 2. Scan across relevant chunks
    for (; chunk_it != chunks_.end(); ++chunk_it) {
        // Stop immediately if this entire chunk starts after end_id
        if (chunk_it->first_id > stop_id) {
            break;
        }

        const auto& entries = chunk_it->chunk->entries;

        std::cout << chunk_it->chunk->entries.size() << '\n';
        std::cout << chunk_it->first_id->to_string() << std::endl;
        for (auto &entry: entries) {
            std::cerr << "DEBUG " << entry.id.to_string() << "\n";
        }

        // Binary search inside the chunk (only needed for the first chunk, O(1) for the rest)
        auto entry_it = std::lower_bound(
            entries.begin(), entries.end(), start_id,
            [inclusive](const Entry& e, StreamId id) {
                return inclusive ? e.id < id : e.id<=id;
            }
        );

        for (; entry_it != entries.end(); ++entry_it) {
            std::cout << "Adding " << entry_it->id.to_string() << std::endl;
            if (entry_it->id > stop_id) {
                return result;
            }
            result.push_back(&(*entry_it));
        }
    }

    return result;

}

/*
 * TODO: Refactor stream id request parsing
 */
std::expected<StreamIdRequest, std::string> StreamIdRequest::add_parse(std::string_view str) {
    auto dash = str.find('-');
    // if (dash == std::string_view::npos) {
    //     return std::unexpected("ERR invalid format");
    // }

    uint64_t ms {};
    uint64_t seq {};

    // a-b
    // Both time and sequence is explict
    try {
        if (dash == std::string_view::npos) {
            throw std::unexpected("ERR invalid format");
        }

        auto [p1, ec1] = std::from_chars(str.data(), str.data() + dash, ms);
        auto [p2, ec2] = std::from_chars(str.data() + dash + 1, str.data() + str.size(), seq);

        if (ec1 != std::errc{} || p1 != str.data() + dash ||
            ec2 != std::errc{} || p2 != str.data() + str.size()) {
                throw std::invalid_argument("Error while parsing");
            }

        if (seq == 0 and ms == 0) {
            return std::unexpected("ERR The ID specified in XADD must be greater than 0-0");
        }


        return StreamIdRequest{ms, seq};
    } catch (...) {

    }
    // a-*
    // Only time is specified, leave sequence number to be resolved
    try {
        if (dash == std::string_view::npos) {
            throw std::unexpected("ERR invalid format");
        }

        auto [p1, ec1] = std::from_chars(str.data(), str.data() + dash, ms);

        if (ec1 != std::errc{} || p1 != str.data() + dash ) {
            throw std::invalid_argument("Error while parsing");
        }


        return StreamIdRequest{ms, std::nullopt};
    } catch (...) {
    }


    // *
    // Leave both time and sequence to be resolved by the stream
    return StreamIdRequest{std::nullopt, std::nullopt};

}


std::expected<StreamId, std::string> Stream::resolve_id(StreamIdRequest stream_id_request) {

    // Both sequence and time are explicit
    if (stream_id_request.ms.has_value() && stream_id_request.seq.has_value()) {

        // If the sequence is less than the last sequence in the stream, reject it
        const auto last_id = get_last_stream_id();

        if (last_id.has_value() && stream_id_request.ms.value() < last_id->ms()) {
            return std::unexpected("ERR The ID specified in XADD is equal or smaller than the target stream top item");
        }

        /* If times are equal, if the sequence is less or equal than the last sequence, reject it */
        if (last_id.has_value() && stream_id_request.ms.value() == last_id->ms() &&
            stream_id_request.seq.value() <= last_id.value().seq()
        ) {
            return std::unexpected("ERR The ID specified in XADD is equal or smaller than the target stream top item");
        }

        // The request is valid
        return StreamId{stream_id_request.ms.value(), stream_id_request.seq.value()};
    }

    // Only the time is explicit, resolve the sequence
    if (stream_id_request.ms.has_value()) {

        // If the sequence is less than the last sequence in the stream, reject it
        const auto last_id = get_last_stream_id();

        if (last_id.has_value() && stream_id_request.ms.value() < last_id->ms()) {
            return std::unexpected("ERR The ID specified in XADD is equal or smaller than the target stream top item");
        }

        // If the times are equal, increase the seq number
        if (last_id.has_value() && stream_id_request.ms.value() == last_id->ms()) {
            return StreamId{stream_id_request.ms.value(), last_id->seq() + 1};
        }

        // 0-0 isn't valid, if the time is 0 the sequence number should start from 1
        if (stream_id_request.ms.value() == 0) {
            return StreamId{stream_id_request.ms.value(), 1};
        }

        // If the time is greater, start new sequence
        return StreamId{stream_id_request.ms.value(), 0};
    }

    // Resolve both time and sequence
    auto current_time_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    return resolve_id({
        .ms = current_time_ms,
        .seq = std::nullopt
    });
}

std::expected<StreamId, std::string> Stream::parse_id_for_range(const std::string_view str, const StreamIdRangeType id_type) const {
    if (str.empty()) {
        return std::unexpected("ERR The ID specified in XADD is empty");
    }

    // "-" resolves to the first stream id in the stream
    if (str == "-") {
        auto first_stream_id = this->get_first_stream_id();

        if (!first_stream_id.has_value()) {
            return std::unexpected("ERR The ID specified in XADD is empty");
        }

        return first_stream_id.value();
    }

    // "+" resolves to the last stream id in the stream
    if (str == "+") {
        auto last_stream_id = this->get_last_stream_id();

        if (!last_stream_id.has_value()) {
            return std::unexpected("ERR The ID specified in XADD is empty");
        }

        return last_stream_id.value();
    }


    // try to parse an explicit stream id
    try {
        uint64_t ms {};
        uint64_t seq {};

        // if the dash isn't present, we need to auto resolve the sequence
        const auto dash = str.find('-');

        if (dash == std::string::npos) {
            // try to only parse the time part of the StreamId

            auto [p1, ec1] = std::from_chars(str.data(), str.data() + str.size(), ms);

            if (ec1 != std::errc{} || p1 != str.data() + str.size()) {
                throw std::invalid_argument("Error while parsing");
            }

            if (id_type == StreamIdRangeType::Start) {
                return StreamId{ms, 0};
            }

            if (id_type == StreamIdRangeType::Stop) {
                return StreamId{ms, get_max_sequence_number()};
            }
        }

        // try to parse both the time and sequence parts
        auto [p1, ec1] = std::from_chars(str.data(), str.data() + dash, ms);
        auto [p2, ec2] = std::from_chars(str.data() + dash + 1, str.data() + str.size(), seq);

        if (ec1 != std::errc{} || p1 != str.data() + dash ||
            ec2 != std::errc{} || p2 != str.data() + str.size()) {
            throw std::invalid_argument("Error while parsing");
        }


        return StreamId{ms, seq};
    } catch (...) {

    }

    return std::unexpected("ERR Couldn't parse the given StreamId");
}

uint64_t Stream::get_max_sequence_number() {
    return UINT64_MAX;
}
