//
// Created by david on 11/26/26.
//

#include "StorageEngine.h"

#include <filesystem>
#include <iostream>
#include <absl/log/log.h>


void StorageEngine::set(std::string_view key, std::string_view value, std::optional<std::chrono::milliseconds> expires_in ) {

    std::optional<TimePoint> time_to_live {};

    if (expires_in) {
        time_to_live = std::chrono::system_clock::now() + expires_in.value();
    }


    auto object = RedisObject {
        .value = std::string(value),
        .expiresAt = time_to_live
    };

    // Check if key already exists

    if (const auto it = elements_.find(key); it != elements_.end()) {
        LOG(INFO) << "Key " << key << " already set, overwriting...";
        // Key found, overwrite it regardless of its type
        elements_[std::string(key)] = std::move(object);
        touch_key(key);
        return;
    }

    // Key non-existent, insertion necessary
    elements_.insert_or_assign(std::string(key),  std::move(object));
    touch_key(key);

}

void StorageEngine::set(std::string_view key, std::string_view value, TimePoint expiry) {
    // TODO: Implement
    auto time_now = std::chrono::system_clock::now();
    set(key,value, std::chrono::duration_cast<std::chrono::milliseconds>(expiry-time_now));
}

size_t StorageEngine::rpush(std::string_view list_key, std::string_view value) {
    const auto it = elements_.find(list_key);

    // the list doesn't exist, we need to create it
    if (it == elements_.end()) {
        elements_.emplace(
            list_key,
            RedisObject {
                .value = std::deque<std::string>{std::string(value)},
                .expiresAt = std::nullopt
            }
        );
        touch_key(list_key);
        return 1;
    }

    // when adding, check for it to be a list
    if (auto* list= std::get_if<RedisList>(&it->second.value)) {
        list->emplace_back(value);
        touch_key(list_key);
        return list->size();
    }

    return 0;
}


size_t StorageEngine::lpush(std::string_view list_key, std::string_view value) {
    const auto it = elements_.find(list_key);

    // the list doesn't exist, we need to create it
    if (it == elements_.end()) {
        elements_.emplace(
            list_key,
            RedisObject {
                .value = std::deque<std::string>{std::string(value)},
                .expiresAt = std::nullopt
            }
        );
        touch_key(list_key);
        return 1;
    }

    // when adding, check for it to be a list
    if (auto* list= std::get_if<RedisList>(&it->second.value)) {
        list->emplace_front(value);
        touch_key(list_key);
        return list->size();
    }

    return 0;
}

std::vector<std::string> StorageEngine::lrange(std::string_view list_key, std::ptrdiff_t start, std::ptrdiff_t stop) {
    // check if key exists
    const auto it = elements_.find(list_key);

    if (it==elements_.end()) {
        return {}; // key not found
    }

    // check if found object is a RedisList
    if (const auto* list = std::get_if<RedisList>(&it->second.value)) {

        if (list->empty()) {
            return {};
        }

        // normalize indices
        if (start < 0) {
            // if abs(start) is greater or equal than the list size, treat it as start = 0
            if (std::abs(start) >= list->size()) {
                start = 0;
            } else {
                start = static_cast<std::ptrdiff_t>(list->size()) + start;
            }
        }

        if (stop < 0) {
            stop = static_cast<std::ptrdiff_t>(list->size()) + stop;
        }

        if (start > stop) {
            return {};
        }

        if (start >= list->size()) {
            return {};
        }

        if (stop >= list->size()) {
            stop = static_cast<std::ptrdiff_t>(list->size())-1;
        }

        std::vector<std::string> result;
        for (std::ptrdiff_t i{start}; i<=stop; ++i) {
            result.emplace_back(list->at(i));
        }

        return result;

    }

    return {};
}

size_t StorageEngine::llen(std::string_view list_key) {
    const auto it = elements_.find(list_key);

    if (it == elements_.end()) {
        return 0; // key not found
    }

    if (const auto* list = std::get_if<RedisList>(&it->second.value)) {
        return list->size();
    }

    return 0;
}

std::optional<std::string> StorageEngine::lpop(std::string_view list_key) {
    const auto it = elements_.find(list_key);

    if (it == elements_.end()) {
        return std::nullopt; // key not found
    }

    if (auto* list = std::get_if<RedisList>(&it->second.value)) {

        if (list->empty()) {
            return std::nullopt;
        }

        auto firstElement = list->front();
        list->pop_front();
        touch_key(list_key);
        return firstElement;
    }

    return std::nullopt;
}

std::vector<std::string> StorageEngine::lpop(std::string_view list_key, size_t numOfElements) {
    const auto it = elements_.find(list_key);

    if (it == elements_.end()) {
        return {}; // key not found
    }

    if (auto* list = std::get_if<RedisList>(&it->second.value)) {

        if (list->empty()) {
            return {};
        }

        if (list->size() < numOfElements) {
            numOfElements = list->size();
        }

        std::vector<std::string> result;
        for (size_t i{}; i<numOfElements; ++i) {
            result.emplace_back(list->front());
            list->pop_front();
        }

        touch_key(list_key);

        return result;
    }

    return {};
}

std::optional<std::string_view> StorageEngine::type(std::string_view key) {
    auto it = elements_.find(key);

    if (it == elements_.end()) {
        return std::nullopt;
    }

    return get_type_name(it->second.value);
}

StorageEngine::XAddResult StorageEngine::xadd(std::string_view stream_key, std::string_view raw_entry_id, std::vector<Field> fields) {

    auto it = elements_.find(stream_key);

    // if stream doesn't exist, we need to create the stream first
    if (it == elements_.end()) {
        elements_.emplace(stream_key.data(), Stream());
        it = elements_.find(stream_key.data());
    }

    // check if the found key holds a stream
    if (auto* stream = std::get_if<RedisStream>(&it->second.value)) {

        auto stream_id_request = StreamIdRequest::add_parse(raw_entry_id);

        if (!stream_id_request.has_value()) {
            return std::unexpected(stream_id_request.error());
        }

        auto stream_id = stream->resolve_id(stream_id_request.value());

        if (!stream_id.has_value()) {
            return std::unexpected(stream_id.error());
        }

        // Append the key value pairs to the stream
        if (stream->append(stream_id.value(), std::move(fields))) {
            std::cerr << "All good, generated stream id: " << stream_id->to_string() << std::endl;

            touch_key(stream_key);

            return stream_id->to_string();
        }

        return std::unexpected("ERR Failed to add entry!");

    }

    return std::unexpected("error, didn't append to stream!");
}

std::vector<const Entry *> StorageEngine::xrange(std::string_view stream_key, std::string_view raw_start_stream_id,
                                                 std::string_view raw_stop_stream_id) {
    auto it = elements_.find(stream_key);

    // no object was found, return empty
    if (it == elements_.end()) {
        return {};
    }

    if (auto* stream = std::get_if<RedisStream>(&it->second.value)) {

        auto start_stream_id = stream->parse_id_for_range(raw_start_stream_id, StreamIdRangeType::Start);
        auto stop_stream_id = stream->parse_id_for_range(raw_stop_stream_id, StreamIdRangeType::Stop);

        if (!start_stream_id.has_value()) {
            return {};
        }

        if (!stop_stream_id.has_value()) {
            return {};
        }

        std::cout << "Start stream id: " << start_stream_id->to_string() << std::endl;
        std::cout << "Stop stream id: " << stop_stream_id->to_string() << std::endl;

        auto res = stream->range(*start_stream_id, *stop_stream_id);

        for (auto& entry : res) {
            std::cout<< entry->id.to_string() << std::endl;
        }

        return res;
    }

    return {};
}

std::vector<const Entry *> StorageEngine::xread(std::string_view stream_key, std::string_view start_stream_id) {
    auto it = elements_.find(stream_key);

    if (it == elements_.end()) {
        return {};
    }

    if (auto* stream = std::get_if<RedisStream>(&it->second.value)) {

        auto start_id = stream->parse_id_for_range(start_stream_id, StreamIdRangeType::Start);
        auto stop_id = stream->get_last_stream_id();

        if (!start_id.has_value()) {
            return {};
        }

        if (!stop_id.has_value()) {
            return {};
        }

        auto res = stream->range(*start_id, *stop_id, false);

        return res;

    }

    return {};
}

std::optional<StreamId> StorageEngine::last_stream_id(std::string_view stream_key) {
    auto it = elements_.find(stream_key);
    if (it == elements_.end()) return std::nullopt;
    if (auto* stream = std::get_if<RedisStream>(&it->second.value)) {
        return stream->get_last_stream_id();
    }
    return std::nullopt;
}


StorageEngine::GetResult StorageEngine::get(std::string_view key) {

    // Check if key exists
    const auto it = elements_.find(key);

    if (it == elements_.end()) {
        return std::nullopt; // Key not found
    }

    // Check if the key has expired
    if (isExpired(it->second)) {
        elements_.erase(it);
        return std::nullopt;
    }

    if (const auto* str = std::get_if<RedisString>(&it->second.value)) {
        LOG(INFO) << "Found string value " << *str << " at key " << key;
        return *str;
    }

    // Returns error if the value stored at key is not a string
    LOG(INFO) << "Stream key " << key << "is existent, but has wrong type";
    return std::unexpected(StorageError::WrongType);
}

StorageEngine::IncrResult StorageEngine::incr(std::string_view key) {

    // Check if key exists
    auto it = elements_.find(key);

    if (it == elements_.end()) {
        LOG(INFO) << "Creating key " << key << " with value 1";
        // If key doesn't exist, create it, set it to 0, and change the iterator to it
        it = elements_.insert_or_assign(std::string(key), RedisObject {
            .value = std::string("1"),
        }).first;

        touch_key(key);

        return 1;
    }

    if (auto * value = std::get_if<RedisString>(&it->second.value)){
        // Try to parse it as an int_64t
        try {
            LOG(INFO) << "Trying to parse " << *value;
            auto parsed_value = static_cast<RedisInteger>(std::stod(*value));

            parsed_value += 1;

            *value = std::to_string(parsed_value);

            touch_key(key);

            return parsed_value;
        } catch (const std::exception&) {
            // Key found, but non-numerical type was found
            return std::unexpected(StorageError::WrongType);
        }
    }

    // Return wrong type if the key doesn't hold a numerical value
    return std::unexpected(StorageError::WrongType);
}

std::vector<std::string> StorageEngine::keys() {
    return elements_ | std::views::keys | std::ranges::to<std::vector>();
}
