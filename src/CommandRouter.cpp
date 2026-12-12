//
// Created by david on 11/27/26.
//

#include "CommandRouter.h"

#include <chrono>
#include <iostream>
#include <ranges>
#include <set>
#include <absl/log/log.h>

#include "resp/Serializer.h"

void CommandRouter::register_defaults() {
    register_command("PING", 1, 2, [](StorageEngine& storage_engine, CommandArgs args, int) {
      return Serializer::serializeSimpleString("PONG");
    });

    register_command("ECHO", 2, 2,[](StorageEngine& storage_engine, CommandArgs args, int) {
      return Serializer::serializeBulkString(args[1]);
    });

    register_command("SET", 3, 5, [](StorageEngine& storage_engine, CommandArgs args, int) {
      std::string_view key = args[1];
      std::string_view value = args[2];

      // check if record has expiry information
      if (args.size() == 5) {

        std::chrono::milliseconds expires_in {};

        const auto time_to_expire = std::stoi(std::string(args[4]));

        if (time_to_expire < 0) {
            return std::string("invalid expiry time");
        }

        /* EX specifies the time in seconds, PX in milliseconds */
        if (to_upper(args[3]) == "EX")
          expires_in = std::chrono::milliseconds(time_to_expire * 1000);
        else if (to_upper(args[3]) == "PX")
          expires_in = std::chrono::milliseconds(time_to_expire);
        else return std::string("invalid expiry option");

        storage_engine.set(key.data(), value.data(), expires_in);
      } else {

        // the record won't expire
        storage_engine.set(key.data(), value.data());
      }

      return Serializer::serializeSimpleString("OK");
    });

    register_command("GET", 2, 2,[](StorageEngine& storage_engine, CommandArgs args, int) -> std::string {

        auto result = storage_engine.get(args[1].data());

        // error
        if (!result)
            return Serializer::serializeBulkString(std::nullopt);

        // non-existent key
        if (!result.value())
            return Serializer::serializeBulkString(std::nullopt);

        const auto value = result.value().value();

        return Serializer::serializeBulkString(value);


    });

    register_command("RPUSH", 3, 99, [this](StorageEngine& storage_engine, CommandArgs args, int) {
      const std::string list_key(args[1]);

      size_t lastSize{};

      for (auto iterator = args.begin() + 2; iterator != args.end(); ++iterator) {
        lastSize = storage_engine.rpush(list_key, *iterator);
      }

      // Clients blocked in BLPOP are served before the elements stay in the list
      notify_key(list_key);

      return Serializer::serializeInteger(static_cast<int64_t>(lastSize));
    });

  register_command("LPUSH", 3, 99, [this](StorageEngine& storage_engine, CommandArgs args, int) {
    const std::string list_key(args[1]);

    size_t lastSize{};

    for (auto iterator = args.begin() + 2; iterator != args.end(); ++iterator) {
      lastSize = storage_engine.lpush(list_key, *iterator);
    }

    notify_key(list_key);

    return Serializer::serializeInteger(static_cast<int64_t>(lastSize));
  });

  register_command("LRANGE", 4, 4, [](StorageEngine& storage_engine, CommandArgs args, int) {
      const auto& list_key = args[1];

      const auto& start = std::stoi(std::string(args[2]));
      const auto& stop = std::stoi(std::string(args[3]));

      const auto listItems = storage_engine.lrange(
        list_key, start, stop
      );

      return Serializer::serializeArray(listItems);
  });

    register_command("LLEN", 2, 2, [](StorageEngine& storage_engine, CommandArgs args, int) {
      const auto& list_key = args[1];

      return Serializer::serializeInteger(static_cast<int64_t>(storage_engine.llen(list_key)));
    });

    register_command("LPOP", 2, 3, [](StorageEngine& storage_engine, CommandArgs args, int) {
      const auto& list_key = args[1];

      std::string response {};

      if (args.size() == 3) {
        const auto& num_of_elements = std::stoi(std::string(args[2]));

        const auto& multiple_elements = storage_engine.lpop(list_key, num_of_elements);

        return Serializer::serializeArray(multiple_elements);
      }

      const auto single_element = storage_engine.lpop(list_key);

      return Serializer::serializeBulkString(single_element);
    });

    /**
     * BLPOP key timeout
     * The timeout is a float in seconds; 0 blocks forever.
     * If the list has an element, replies immediately with [key, element].
     * Otherwise the client is blocked until a push delivers an element,
     * or the timeout elapses and a null array is sent.
     */
    register_command("BLPOP", 3, 3, [this](StorageEngine& storage_engine, CommandArgs args, int fd) -> std::optional<std::string> {
      const std::string list_key(args[1]);

      double timeout {};
      try {
        timeout = std::stod(std::string(args[2]));
      } catch (const std::exception&) {
        return std::string("-ERR timeout is not a float\r\n");
      }

      if (timeout < 0) {
        return std::string("-ERR timeout is negative\r\n");
      }

        auto callback = [&storage_engine, list_key]() -> std::optional<std::string> {
            auto result = storage_engine.lpop(list_key);
            if (!result) return std::nullopt;
            return Serializer::serializeArray({list_key, *result});
        };


        // try to execute the callback immediately to see if the requested data is available
        if (auto reply = callback()) {
            return *reply;
        }

      std::optional<std::chrono::system_clock::time_point> deadline {};

      // timeout 0 means wait forever
      if (timeout > 0) {
        deadline = std::chrono::system_clock::now()
          + std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::duration<double>(timeout));
      }

        std::vector<std::string> watched_keys {list_key};
        auto client = std::make_shared<BlockedClient>(
          fd, watched_keys, deadline, Serializer::nullArray, callback, false
        );
        block_client(client);
      // no immediate reply, the response is delivered by serve_blocked or tick
      return std::nullopt;
    });

    register_command("TYPE", 2, 2, [](StorageEngine& storage_engine, CommandArgs args,int) {
        const auto& key = args[1];

        auto type_name = storage_engine.type(key);

        if (!type_name.has_value()) {
            return Serializer::serializeSimpleString("none");
        }

        return Serializer::serializeSimpleString(type_name.value().data());
    });

    register_command("XADD", 5, 99, [this](StorageEngine& storage_engine, CommandArgs args, int) {

        const auto& stream_key = args[1];
        const auto& entry_id = args[2];

        // iterate through all fields
        std::vector<Field> fields;
        for (auto it = args.begin()+3; it != args.end(); it = it+2) {
            fields.emplace_back(it->data(), (it+1)->data());
        }

        auto result = storage_engine.xadd(stream_key, entry_id, fields);

        if (!result.has_value()) {
            return Serializer::serializeSimpleError(result.error());
        }

        // Only notify the stream_key if the add was successful
        notify_key(stream_key);

        return Serializer::serializeBulkString(result.value());
    });

    register_command("XRANGE", 4, 4, [](StorageEngine& storage_engine, CommandArgs args, int) {

        const auto& stream_key = args[1];
        const auto& start_id = args[2];
        const auto& end_id = args[3];

        auto entries = storage_engine.xrange(stream_key, start_id, end_id);

        std::vector<RespValue> response {};

        for (const auto& entry : entries) {

            std::vector<RespValue> fields_vec;

            for (const auto& [k, v] : entry->fields) {
                fields_vec.push_back(RespValue{k});
                fields_vec.push_back(RespValue{variant_to_string(v)});
            }

            std::vector<RespValue> entry_vec;

            entry_vec.push_back(RespValue{entry->id.to_string()});
            entry_vec.push_back(RespValue{std::move(fields_vec)});

            response.push_back(RespValue{std::move(entry_vec)});
        }


        return Serializer::serializeArray(RespValue{std::move(response)});

    });

    // XREAD STREAMS streamA streamB streamC streamD  + + + +
    register_command("XREAD", 4, 99, [this](StorageEngine& storage_engine, CommandArgs args, int fd) -> std::optional<std::string> {
        // stream_key stream_id pairs

        double timeout {-1};
        size_t stream_pairs_offset {2};

        // Check if block is present
        if (args.size() >= 6 && to_upper(args[1]) == "BLOCK") {
            try {
                timeout = std::stod(std::string(args[2]));
            } catch (const std::exception&) {
                return std::string("-ERR timeout is not a float\r\n");
            }

            if (timeout < 0) {
                return std::string("-ERR timeout is negative\r\n");
            }

            // XREAD BLOCK <block_ms> STREAMS s1 id1 s2 id2 ...
            stream_pairs_offset += 2;
        }

        using Streams = std::vector<std::pair<std::string, std::string>>;

        Streams streams {};

        std::vector<std::string> watched_keys {};

        size_t pairs {(args.size() - stream_pairs_offset)/2};

        if ((args.size() - stream_pairs_offset) % 2 !=0) {
            return Serializer::serializeSimpleError("-ERR invalid number of args");
        }

        // Process the streams from the command
        for (size_t i{stream_pairs_offset}; i<pairs+stream_pairs_offset; ++i) {
            const auto& stream_key = args[i];
            const auto& stream_id = args[i+pairs];

            streams.emplace_back(stream_key, stream_id);
            watched_keys.push_back(stream_key);
            std::cout << "Pushed back key " << stream_key << std::endl;
        }

        // "$" means "entries added after this command was received", so it must be
        // resolved to a concrete ID now. Resolving it later (inside the wake-up
        // callback) would move the target past the entry that just arrived.
        for (auto& [key, start_id] : streams) {
            if (start_id == "$") {
                start_id = storage_engine.last_stream_id(key).value_or(StreamId{0, 0}).to_string();
            }
        }

        auto callback = [&storage_engine, streams]() -> std::optional<std::string> {
            std::vector<RespValue> result;
            for (const auto& [key, start_id] : streams) {
                auto entries = storage_engine.xread(key, start_id);
                if (!entries.empty()) {
                    result.push_back(RespValue{build_resp_stream(key, entries)});
                }
            }
            if (result.empty()) return std::nullopt;
            return Serializer::serializeArray(RespValue{std::move(result)});
        };

        // Check if data is available right away.
        if (auto reply = callback()) {
            return *reply;
        }


        // If there's no blocking, return empty array right away;
        if (timeout == -1) {
            std::cout << "No blocking detected, returning right away" << std::endl;
            return Serializer::nullArray;
        }

        std::optional<std::chrono::system_clock::time_point> deadline {};

        if (timeout > 0) {
            deadline = std::chrono::system_clock::now()
          + std::chrono::milliseconds(static_cast<int64_t>(timeout));
        }

        auto client = std::make_shared<BlockedClient>(
            fd, watched_keys, deadline, Serializer::nullArray, callback, false
        );
        block_client(client);

        std::cout << "Blocked client " << fd << std::endl;

        return std::nullopt;
    });

    register_command("INCR", 2, 2, [](StorageEngine& storage_engine, CommandArgs args, int) {
        const auto& key = args[1];

        auto result = storage_engine.incr(key);

        if (!result.has_value() or !result->has_value()) {
            return Serializer::serializeSimpleError("ERR value is not an integer or out of range");
        }

        return Serializer::serializeInteger(**result);
    });

    register_command("MULTI",  1, 1, [this](StorageEngine& storage_engine, CommandArgs args, int fd) -> std::string {

        create_queue(fd);

        return Serializer::serializeSimpleString("OK");
    });

    register_command("EXEC", 1,1,[this](StorageEngine& storage_engine, CommandArgs args, int fd) -> std::string {
        // Check if there's a queue for the client

        auto queue_it = command_queues_.find(fd);

        if (queue_it == command_queues_.end())
           return Serializer::serializeSimpleError("ERR EXEC without MULTI");

        // If any keys that the client was WATCHING were modified, abort the transaction
        if (auto it = clients_.find(fd); it!=clients_.end() && it->second.watched_key_dirty) {
            // discard the queued commands
            command_queues_.erase(fd);

            // clear the watched keys

            for (auto &watch_key : it->second.watched_keys) {
                watched_keys_.erase(watch_key);
            }

            clients_.erase(fd);

            return Serializer::nullArray;
        }

        std::string result {};

        std::vector<std::string> fun_responses {};
        for (auto &func : queue_it->second) {
            auto r = std::invoke(func);

            if (!r) continue;

            fun_responses.emplace_back(*r);
        }

        if (fun_responses.empty()) {
            result = Serializer::emptyArray;
        } else {
            result = Serializer::serializeRespArray(fun_responses);
        }

        // Clear the queue after invoking all functions

        command_queues_.erase(fd);

        return result;

    });

    register_command("DISCARD", 1,1,[this](StorageEngine& storage_engine, CommandArgs args, int fd) -> std::string {
        if (auto it = command_queues_.find(fd); it == command_queues_.end())
            return Serializer::serializeSimpleError("ERR DISCARD without MULTI");

        // if the client had a command queue, remove it
        command_queues_.erase(fd);

        // clear the watched keys
        if (auto it = clients_.find(fd); it!=clients_.end()) {
            for (auto &watch_key : it->second.watched_keys) {
                watched_keys_.erase(watch_key);
            }
            clients_.erase(fd);
        }

        return Serializer::serializeSimpleString("OK");
    });


    register_command("WATCH", 2,99, [this](StorageEngine& storage_engine, CommandArgs args, int fd) -> std::string {

        std::unordered_set<std::string> keys {};

        // Copy all the keys given as args in a set
        std::copy(args.begin()+1, args.end(), std::inserter(keys, keys.end()));


        // update the watched_keys_ reverse map as well
        for (auto &key : keys)
            watched_keys_[key].insert(fd);

        // client state doesn't exist
        if (auto it = clients_.find(fd); it == clients_.end()) {
            clients_.insert({
                fd,
                ClientState {
                    .in_multi = false,
                    .watched_key_dirty = false,
                    .watched_keys = std::move(keys),
                }
            });
        } else {
            // client state already exists, update only watched keys
            it->second.watched_keys.insert(keys.begin(), keys.end());
        }


        return Serializer::serializeSimpleString("OK");
    });

    register_command("UNWATCH", 1,1, [this](StorageEngine& storage_engine, CommandArgs args, int fd) -> std::string {

        auto it = clients_.find(fd);

        if (it == clients_.end()) {
            LOG(INFO) << "Client " << fd << " doesn't watch any keys.";
            return Serializer::serializeSimpleString("OK");
        }

        for (auto& keys = it->second.watched_keys; auto &key : keys)
            watched_keys_[key].erase(fd);

        clients_.erase(fd);

        return Serializer::serializeSimpleString("OK");
    });

    register_command("INFO",2,2,[this](StorageEngine& storage_engine, CommandArgs args, int fd) -> std::string {
        const auto& section = args[1];

        if (section!="replication")
            return "";



        return Serializer::serialize(replication_state_);

    });
}

void CommandRouter::block_client(std::shared_ptr<BlockedClient> client) {

    // fd o(1) lookup for client closed event
    blocked_by_fd_.insert({
        client->fd,
        client
    });

    for (auto &key : client->watched_keys) {
        std::cout << "Watched key: " << key << std::endl;
        //std::cerr << "Watching for key " << key << std::endl;
        if (!blocked_by_key_.contains(key)){
            blocked_by_key_.insert({key, {client}});
            std::cout << "Appended client to existent key " << key << std::endl;
        } else {
            blocked_by_key_[key].push_back(client);
            std::cout << "Pushed client " << key << std::endl;
        }
    }

}

void CommandRouter::unblock_client(std::shared_ptr<BlockedClient> client) {
    client->resolved = true;

    for (auto &key: client->watched_keys) {
        // removed client from each key list
        std::erase(blocked_by_key_[key], client);

        if (blocked_by_key_[key].empty()) {
            blocked_by_key_.erase(key);
        }
    }

    blocked_by_fd_.erase(client->fd);
}

void CommandRouter::notify_key(const std::string& key) {
    auto key_it = blocked_by_key_.find(key);

    // key doesn't have blocked clients
    if (key_it == blocked_by_key_.end()) {
        std::cerr << "NOTIFY_KEY: Key " << key  << " not existent.";
        return;
    }

    std::cerr << "Resolving clients on " << key << std::endl;

    for (auto it = key_it->second.begin(); it != key_it->second.end(); ) {
        // try to execute callback function and check if returns something

        std::cout << "Trying to resolve " << it->get()->fd << std::endl;

        auto client = *it++;

        if (client->resolved) {
            std::cout << "Client " << client->fd << " already resolved" << std::endl;
            continue;
        }

        // if there's a response, deliver it and unblock the client
        if (auto reply = client->callback()) {
            std::cout << "Serving client " << client->fd << std::endl;
            deliver(client->fd, *reply);
            unblock_client(client);
        } else {
            std::cout << "Client " << client->fd << " still remains blocked" << std::endl;
        }

    }
}

void CommandRouter::create_queue(int fd) {
    auto it = command_queues_.find(fd);

    if (it != command_queues_.end()) {
        // fd already has a command queue, return
        return;
    }

    command_queues_.insert({fd, {}});
}

bool CommandRouter::is_transaction_context_command(std::string_view cmd) {
    return cmd == "EXEC" || cmd == "DISCARD";
}

void CommandRouter::mark_watched_key_dirty(std::string_view key) {
    // invalid key
    if (key.empty()) {
        return;
    }


    LOG(INFO) << "Marking key " << key;

    auto it = watched_keys_.find(std::string(key));

    if (it == watched_keys_.end()) {
        LOG(INFO) << "Key " << key << " isn't being watched currently.";
        return; // Key isn't currently watched
    }

    for (auto fd : it->second) {
        clients_.at(fd).watched_key_dirty = true;
        LOG(INFO) << "Marked watched_key_dirty for client " << fd;
    }
}


void CommandRouter::tick() {
    const auto now = std::chrono::system_clock::now();

    std::vector<std::shared_ptr<BlockedClient>> expired_clients {};


    // Mark the expired clients
    for (auto it = blocked_by_fd_.begin(); it!=blocked_by_fd_.end(); ) {

        auto client = *(it++);

        // timeout has expired, return the timeout reply string
        if (client.second->deadline.has_value() and now >= client.second->deadline.value()) {
            std::cerr << "Timeout for client " << client.second->fd << ", delivering timeout reply: " << client.second->timeout_reply << std::endl;
            deliver(client.first, client.second->timeout_reply);

            unblock_client(client.second);
        }
    }


}

void CommandRouter::on_client_closed(int fd) {
    if (auto it = blocked_by_fd_.find(fd); it != blocked_by_fd_.end()) {
        unblock_client(it->second);
    }

    if (auto it = command_queues_.find(fd); it != command_queues_.end()) {
        // if the client had a command queue, remove it
        command_queues_.erase(fd);
    }

    // remove client from clients_ and cleanup watched keys

    if (auto it = clients_.find(fd); it != clients_.end()) {

        for (auto &key : it->second.watched_keys) {
            watched_keys_.at(key).erase(fd);
        }

        clients_.erase(fd);

    }
}

void CommandRouter::deliver(int fd, const std::string& reply) {
    if (delivery_) {
        delivery_(fd, reply);
    } else {
        std::cerr << "No delivery callback, dropped reply for fd " << fd << std::endl;
    }
}
