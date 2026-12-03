//
// Created by david on 11/26/26.
//

#include "StorageEngine.h"

#include <filesystem>
#include <iostream>


void StorageEngine::set(std::string_view key, std::string_view value, std::optional<std::chrono::milliseconds> expires_in ) {
    // no expiry time
    if (!expires_in.has_value()) {
        elements_.emplace(key, RedisObject {
            .value = value.data(),
            .expiresAt = std::nullopt
        });
    } else {
        elements_.emplace(key, RedisObject {
            .value = value.data(),
            .expiresAt = std::chrono::system_clock::now() + expires_in.value()
        });
    }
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
        return 1;
    }

    // when adding, check for it to be a list
    if (auto* list= std::get_if<RedisList>(&it->second.value)) {
        list->emplace_back(value);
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
        return 1;
    }

    // when adding, check for it to be a list
    if (auto* list= std::get_if<RedisList>(&it->second.value)) {
        list->emplace_front(value);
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

        auto stream_id_request = StreamIdRequest::parse(raw_entry_id);

        if (!stream_id_request.has_value()) {
            return std::unexpected(stream_id_request.error());
        }

        auto stream_id = stream->resolve_id(stream_id_request.value());

        if (!stream_id.has_value()) {
            return std::unexpected(stream_id.error());
        }

        std::cerr << "All good, generated stream id: " << stream_id->to_string() << std::endl;

        // Append the key value pairs to the stream
        stream->append(stream_id.value(), std::move(fields));

        return stream_id->to_string();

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

        auto start_id_request = StreamIdRequest::parse(raw_start_stream_id);

        if (!start_id_request.has_value()) {
            return {};
        }

        auto stop_id_request = StreamIdRequest::parse(raw_stop_stream_id);

        if (!stop_id_request.has_value()) {
            return {};
        }

        // if the start id doesn't have a sequence number, default it to 0
        if (!start_id_request->seq.has_value()) {
            start_id_request->seq = 0;
        }


        // if the end id doesn't have a sequence number, default it to the last sequence
        if (!stop_id_request->seq.has_value()) {
            stop_id_request->seq = Stream::get_max_sequence_number();
        }

        auto start_stream_id = StreamId(start_id_request->ms.value(), start_id_request->seq.value());
        auto stop_stream_id = StreamId(stop_id_request->ms.value(), stop_id_request->seq.value());

        std::cout << "Start stream id: " << start_stream_id.to_string() << std::endl;
        std::cout << "Stop stream id: " << stop_stream_id.to_string() << std::endl;

        auto res = stream->range(start_stream_id, stop_stream_id);

        for (auto& entry : res) {
            std::cout<< entry->id.to_string() << std::endl;
        }

        return res;
    }

    return {};
}


StorageEngine::GetResult StorageEngine::get(std::string_view key) {
    const auto it = elements_.find(key);

    if (it == elements_.end()) {
        return std::nullopt; // Key not found
    }

    if (isExpired(it->second)) {
        elements_.erase(it);
        return std::nullopt;
    }

    if (const auto* str = std::get_if<RedisString>(&it->second.value)) {
        return std::string_view{*str};
    }

    return std::unexpected(StorageError::WrongType);
}
