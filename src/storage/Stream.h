//
// Created by david on 11/27/26.
//

#ifndef REDIS_STARTER_CPP_STREAM_H
#define REDIS_STARTER_CPP_STREAM_H
#include <array>
#include <charconv>
#include <cstdint>
#include <deque>
#include <expected>
#include <memory>
#include <optional>
#include <unordered_map>
#include <variant>
#include <vector>

#include "../resp/Serializer.h"

using Value = std::variant<int64_t, double, bool, std::string>;

inline std::string variant_to_string(const Value& v) {
    return std::visit([](const auto& arg) -> std::string {
        using T = std::decay_t<decltype(arg)>;

        if constexpr (std::is_same_v<T, std::string>) {
            return arg; // Already a string, return as-is
        } else if constexpr (std::is_same_v<T, bool>) {
            return arg ? "true" : "false"; // Optional: format bools as text instead of "1"/"0"
        } else {
            return std::to_string(arg); // Handles long and double
        }
    }, v);
}

using Field = std::pair<std::string, Value>;


enum class StreamIdError {
    InvalidStreamId,
};

enum class StreamIdRangeType {
    Start,
    Stop
};

struct StreamIdRequest {
    std::optional<uint64_t> ms;
    std::optional<uint64_t> seq;

    static std::expected<StreamIdRequest, std::string> add_parse(std::string_view str);
};



class StreamId {
public:
    explicit StreamId(uint64_t ms = 0, uint64_t seq = 0) : ms_(ms), seq_(seq) {}

    auto operator<=>(const StreamId&) const = default;

    [[nodiscard]] uint64_t ms() const {
        return ms_;
    }

    [[nodiscard]] uint64_t seq() const {
        return seq_;
    }

    [[nodiscard]] std::string to_string() const {
        return std::to_string(ms()) + "-" + std::to_string(seq());
    }
private:
    uint64_t ms_ {0};
    uint64_t seq_ {0};
};

struct Entry {
    StreamId id;
    std::vector<Field> fields;
};

struct Chunk {
    static constexpr int CAPACITY = 128;
    std::vector<Entry> entries;

    Chunk() {
        entries.reserve(CAPACITY);
    }

    [[nodiscard]] bool is_full() const {
        return entries.size() >= CAPACITY;
    }
};

struct ChunkMeta {
    std::optional<StreamId> first_id;
    std::optional<StreamId> last_id;
    std::unique_ptr<Chunk> chunk;
};


std::vector<RespValue> build_resp_stream(const std::string& stream_key, const std::vector<const Entry*>& entries);

class Stream {
public:
    Stream() = default;
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;
    Stream(Stream&&) noexcept = default;
    Stream& operator=(Stream&&) noexcept = default;


    bool append(StreamId id, std::vector<Field> fields);
    std::vector<const Entry*> range(StreamId start_id, StreamId stop_id, bool inclusive=true);

    std::expected<StreamId, std::string> resolve_id(StreamIdRequest stream_id_request);

    /**
     * Checks if the specified stream_id doesn't conflict with past records.
     * time < last_time : Invalid
     * time == last_time, seq <= last_seq : Invalid
     * 0-0 : invalid (0-1 valid)
     * @param stream_id
     * @return
     */
    [[nodiscard]] bool id_valid_for_append(StreamId stream_id) const;

    std::expected<StreamId, std::string> parse_id_for_range(std::string_view str, StreamIdRangeType id_type) const;

    [[nodiscard]] std::optional<StreamId> get_last_stream_id() const {
        if (chunks_.empty()) {
            return std::nullopt;
        }
        return chunks_.back().last_id;
    }

    [[nodiscard]] std::optional<StreamId> get_first_stream_id() const {
        if (chunks_.empty()) {
            return std::nullopt;
        }
        return chunks_.front().first_id;
    }

    /**
     * Return the maximum sequence number of the ids with the same time
     * @param start_id
     * @return
     */
    static uint64_t get_max_sequence_number() ;
private:
    std::deque<ChunkMeta> chunks_;
};


#endif //REDIS_STARTER_CPP_STREAM_H
