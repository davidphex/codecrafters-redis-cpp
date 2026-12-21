//
// Created by david on 12/18/26.
//

#include "StreamCommands.h"

#include <chrono>
#include <iostream>
#include <utility>
#include <vector>

#include <absl/strings/ascii.h>

#include "resp/Serializer.h"
#include "storage/Stream.h"

CommandResult XaddCommand(CommandContext& context, const CommandArgs& args) {

    const auto& stream_key = args[1];
    const auto& entry_id = args[2];

    // iterate through all fields
    std::vector<Field> fields;
    for (auto it = args.begin()+3; it != args.end(); it = it+2) {
        fields.emplace_back(it->data(), (it+1)->data());
    }

    auto result = context.storage_engine.xadd(stream_key, entry_id, fields);

    if (!result.has_value()) {
        return {.client_reply = Serializer::serializeSimpleError(result.error())};
    }

    // Only notify the stream_key if the add was successful
    context.router.notify_key(stream_key);

    return {.client_reply = Serializer::serializeBulkString(result.value())};
}

CommandResult XrangeCommand(CommandContext& context, const CommandArgs& args) {

    const auto& stream_key = args[1];
    const auto& start_id = args[2];
    const auto& end_id = args[3];

    auto entries = context.storage_engine.xrange(stream_key, start_id, end_id);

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


    return {.client_reply = Serializer::serializeArray(RespValue{std::move(response)})};
}

// XREAD STREAMS streamA streamB streamC streamD  + + + +
CommandResult XreadCommand(CommandContext& context, const CommandArgs& args) {
    // stream_key stream_id pairs

    double timeout {-1};
    size_t stream_pairs_offset {2};

    // Check if block is present
    if (args.size() >= 6 && absl::AsciiStrToUpper(args[1]) == "BLOCK") {
        try {
            timeout = std::stod(std::string(args[2]));
        } catch (const std::exception&) {
            return {.client_reply = "-ERR timeout is not a float\r\n"};
        }

        if (timeout < 0) {
            return {.client_reply = "-ERR timeout is negative\r\n"};
        }

        // XREAD BLOCK <block_ms> STREAMS s1 id1 s2 id2 ...
        stream_pairs_offset += 2;
    }

    using Streams = std::vector<std::pair<std::string, std::string>>;

    Streams streams {};

    std::vector<std::string> watched_keys {};

    size_t pairs {(args.size() - stream_pairs_offset)/2};

    if ((args.size() - stream_pairs_offset) % 2 !=0) {
        return {.client_reply = Serializer::serializeSimpleError("-ERR invalid number of args")};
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
            start_id = context.storage_engine.last_stream_id(key).value_or(StreamId{0, 0}).to_string();
        }
    }

    // Careful: capture the engine (which outlives the command), not the context
    auto& storage_engine = context.storage_engine;

    auto callback = [&storage_engine, streams]() -> CommandResult {
        std::vector<RespValue> result;
        for (const auto& [key, start_id] : streams) {
            auto entries = storage_engine.xread(key, start_id);
            if (!entries.empty()) {
                result.push_back(RespValue{build_resp_stream(key, entries)});
            }
        }
        if (result.empty()) return {};
        return {.client_reply = Serializer::serializeArray(RespValue{std::move(result)})};
    };

    // Check if data is available right away.
    if (auto result = callback(); result.client_reply) {
        return result;
    }


    // If there's no blocking, return empty array right away;
    if (timeout == -1) {
        std::cout << "No blocking detected, returning right away" << std::endl;
        return {.client_reply = Serializer::nullArray};
    }

    std::optional<std::chrono::system_clock::time_point> deadline {};

    if (timeout > 0) {
        deadline = std::chrono::system_clock::now()
      + std::chrono::milliseconds(static_cast<int64_t>(timeout));
    }

    auto on_timeout = [] { return Serializer::nullArray; };
    auto client = std::make_shared<BlockedClient>(
        context.client_fd, watched_keys, deadline, on_timeout, callback, false
    );
    context.router.block_client(client);

    std::cout << "Blocked client " << context.client_fd << std::endl;

    return {};
}

void register_stream_commands(CommandRouter& router) {
    router.register_command("XADD", 5, 99, &XaddCommand);
    router.register_command("XRANGE", 4, 4, &XrangeCommand);
    router.register_command("XREAD", 4, 99, &XreadCommand);
}
