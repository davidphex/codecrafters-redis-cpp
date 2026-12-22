//
// Created by david on 11/26/26.
//

#ifndef REDIS_STARTER_CPP_STORAGE_H
#define REDIS_STARTER_CPP_STORAGE_H
#include <expected>
#include <functional>
#include <string>
#include <unordered_map>
#include <absl/log/log.h>

#include "RedisObject.h"

enum class StorageError {
    WrongType
};

struct StringHash {
    using is_transparent = void;
    size_t operator()(std::string_view sv) const noexcept {
        return std::hash<std::string_view>{}(sv);
    }
};

using KeyModifiedCallback = std::function<void(std::string_view)>;

class StorageEngine {
private:

    std::unordered_map<std::string, RedisObject, StringHash, std::equal_to<>> elements_ {};

    static bool isExpired(const RedisObject& object) {
        return object.expiresAt.has_value() and std::chrono::system_clock::now() >= object.expiresAt.value();
    }

    void touch_key(std::string_view key) {
        if (on_key_modified_) {
            try {
                on_key_modified_(key);
            } catch (const std::exception&e ) {
                LOG(ERROR) << e.what();
            }
        }
    }

    KeyModifiedCallback on_key_modified_;

public:

    /**
     * Set key to hold the string value.
     * If key already holds a value, it is overwritten, regardless of its type.
     * Any previous time to live associated with the key is discarded on successful SET operation.
     * @param key The name of the key
     * @param value The string value to set
     * @param expires_in Optional: time to expiry in milliseconds
     */
    void set(std::string_view key, std::string_view value, std::optional<std::chrono::milliseconds> expires_in = std::nullopt);

    void set(std::string_view key, std::string_view value, TimePoint expiry);

    /**
     * Appends value to end of the list_key list. If list doesn't exist, it creates a new one
     * @param list_key
     * @param value
     * @return the number of elements in the list
     */
    size_t rpush(std::string_view list_key, std::string_view value);

    /**
     * Appends value to the beginning of the list_key list. If list doesn't exist, it creates a new one
     * @param list_key
     * @param value
     * @return the number of elements in the list
     */
    size_t lpush(std::string_view list_key, std::string_view value);

    /**
     * Retrieves elements from list_key list from lower to upper (inclusive).
     * If list doesn't exist, returns empty array.
     * Indices can be negative. Normalize indices before validating.
     * If start >= list.size(), return empty array
     * If stop >= list.size(), then stop = list.size()-1
     * If start > stop, return empty array
     * @param list_key
     * @param start
     * @param stop
     * @return list of items
     */
    std::vector<std::string> lrange(std::string_view list_key, std::ptrdiff_t start, std::ptrdiff_t stop);


    /**
     * Returns the length of the list. Returns 0 if list doesn't exist
     * @param list_key size_t
     * @return
     */
    size_t llen(std::string_view list_key);

    /**
     * Removes and returns the first element of the list.
     * If the list is empty or doesn't exist, it returns std::nullopt
     * @param list_key
     * @return
     */
    std::optional<std::string> lpop(std::string_view list_key);


    /**
     * Removes and returns the first numOfElements of the list.
     * @param list_key
     * @param numOfElements
     * @return
     */
    std::vector<std::string> lpop(std::string_view list_key, size_t numOfElements);

    /**
     * Returns the type of the value stored at the given key.
     * If key isn't found, returns std::nullopt
     * @param key
     * @return
     */
    std::optional<std::string_view> type(std::string_view key);

    /**
     * Adds multiple key value pairs to a stream with stream_key
     * @param stream_key the key of the stream
     * @param fields
     * @return the ID of the entry
     */
    using XAddResult = std::expected<std::string, std::string>;
    XAddResult xadd(std::string_view stream_key, std::string_view raw_entry_id, std::vector<Field> fields);

    /**
     * Returns all entries ranging from start to end StreamId on stream stream_key
     * @param stream_key
     * @param raw_start_stream_id
     * @param raw_stop_stream_id
     * @return
     */
    std::vector<const Entry *> xrange(std::string_view stream_key, std::string_view raw_start_stream_id,
                                      std::string_view raw_stop_stream_id);

    /**
     * Returns all entries from stream stream_key starting from start_stream_id
     * @param stream_key
     * @param start_stream_id
     * @return
     */
    std::vector<const Entry*> xread(std::string_view stream_key, std::string_view start_stream_id);

    std::optional<StreamId> last_stream_id(std::string_view stream_key);


    using GetResult = std::expected<std::optional<RedisString>, StorageError>;
    /**
     * Get the value of key. If the key does not exist, nil is returned.
     * An error is returned if the value stored at key is not a string, because GET only handles string values.
     * @param key The name of the key.
     * @return The value of the key, otherwise std::nullopt
     */
    GetResult get(std::string_view key);


    using IncrResult = std::expected<std::optional<RedisInteger>, StorageError>;
    /**
     * Increments the number stored at key by one.
     * If the key does not exist, it is set to 0 before performing the operation.
     * An error is returned if the key contains a value of the wrong type or contains a string that can not be represented as integer.
     * This operation is limited to 64 bit signed integers.
     * Note: this is a string operation because Redis does not have a dedicated integer type.
     * The string stored at the key is interpreted as a base-10 64-bit signed integer to execute the operation.
     * Redis stores integers in their integer representation, so for string values that actually hold an integer,
     * there is no overhead for storing the string representation of the integer.
     * @param key The name of the key.
     * @return Integer reply: the value of the key after the increment.
     */
    IncrResult incr(std::string_view key);

    void set_on_key_modified(KeyModifiedCallback cb) {
        on_key_modified_ = std::move(cb);
    }

    /**
     * Returns all the keys in the database.
     * @return
     */
    std::vector<std::string> keys();
};


#endif //REDIS_STARTER_CPP_STORAGE_H
