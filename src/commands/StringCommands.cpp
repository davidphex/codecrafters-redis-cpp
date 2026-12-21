//
// Created by david on 12/12/26.
//

#include "StringCommands.h"

#include <absl/strings/ascii.h>

#include "resp/Serializer.h"

CommandResult SetCommand(CommandContext& context, const CommandArgs& args) {

    std::string_view key = args[1];
    std::string_view value = args[2];

    // check if record has expiry information
    if (args.size() == 5) {

        std::chrono::milliseconds expires_in {};

        const auto time_to_expire = std::stoi(std::string(args[4]));

        if (time_to_expire < 0) {
            return {.client_reply = Serializer::serializeSimpleError("ERR invalid expiry time")};
        }

        /* EX specifies the time in seconds, PX in milliseconds */
        if (absl::AsciiStrToUpper(args[3]) == "EX")
            expires_in = std::chrono::milliseconds(time_to_expire * 1000);
        else if (absl::AsciiStrToUpper(args[3]) == "PX")
            expires_in = std::chrono::milliseconds(time_to_expire);
        else return {.client_reply = Serializer::serializeSimpleError("ERR invalid expiry option")};

        context.storage_engine.set(key, value, expires_in);
    } else {

        // the record won't expire
        context.storage_engine.set(key, value);
    }

    // successful writes are propagated verbatim to the replicas
    return {
        .client_reply = Serializer::serializeSimpleString("OK"),
        .replica_broadcast = context.raw_command_bytes,
        .is_write = true
    };
}

CommandResult GetCommand(CommandContext& context, const CommandArgs& args) {
    auto result = context.storage_engine.get(args[1]);

    // error
    if (!result)
        return {.client_reply = Serializer::serializeBulkString(std::nullopt)};

    // non-existent key
    if (!result.value())
        return {.client_reply = Serializer::serializeBulkString(std::nullopt)};

    const auto value = result.value().value();

    return {.client_reply = Serializer::serializeBulkString(value)};
}

CommandResult IncrCommand(CommandContext& context, const CommandArgs& args) {
    const auto& key = args[1];

    auto result = context.storage_engine.incr(key);

    if (!result.has_value() or !result->has_value()) {
        return {.client_reply = Serializer::serializeSimpleError("ERR value is not an integer or out of range")};
    }

    return {.client_reply = Serializer::serializeInteger(**result)};
}

void register_string_commands(CommandRouter& router) {
    router.register_command("SET", 3, 5, &SetCommand);
    router.register_command("GET", 2, 2, &GetCommand);
    router.register_command("INCR", 2, 2, &IncrCommand);
}
