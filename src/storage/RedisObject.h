//
// Created by david on 11/26/26.
//

#ifndef REDIS_STARTER_CPP_RECORD_H
#define REDIS_STARTER_CPP_RECORD_H
#include <chrono>
#include <deque>
#include <string>
#include <variant>

#include "Stream.h"

using TimePoint = std::chrono::system_clock::time_point;

using RedisString = std::string;
using RedisList = std::deque<std::string>;
using RedisStream = Stream;
using RedisInteger = int64_t;

using RedisValue = std::variant<RedisString, RedisList, RedisStream, RedisInteger>;

constexpr std::array<std::string_view, std::variant_size_v<RedisValue>> RedisValueTypeNames = {
    "string",
    "list",
    "stream",
    "integer",
};

constexpr std::string_view get_type_name(const RedisValue& v) {
    if (v.valueless_by_exception()) return "invalid";
    return RedisValueTypeNames[v.index()];
}

inline auto expiry_from_ms(uint64_t ms) -> TimePoint {
    return TimePoint{
        std::chrono::duration_cast<std::chrono::system_clock::duration>(
            std::chrono::milliseconds{ms}
        )
    };
}

struct RedisObject {
    RedisValue value;
    std::optional<TimePoint> expiresAt;
};

#endif //REDIS_STARTER_CPP_RECORD_H
