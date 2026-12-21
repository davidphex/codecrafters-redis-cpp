//
// Created by david on 12/18/26.
//

#include "ListCommands.h"

#include <chrono>
#include <stdexcept>

#include "resp/Serializer.h"

CommandResult RpushCommand(CommandContext& context, const CommandArgs& args) {
    const std::string list_key(args[1]);

    size_t lastSize{};

    for (auto iterator = args.begin() + 2; iterator != args.end(); ++iterator) {
        lastSize = context.storage_engine.rpush(list_key, *iterator);
    }

    // Clients blocked in BLPOP are served before the elements stay in the list
    context.router.notify_key(list_key);

    return {.client_reply = Serializer::serializeInteger(static_cast<int64_t>(lastSize))};
}

CommandResult LpushCommand(CommandContext& context, const CommandArgs& args) {
    const std::string list_key(args[1]);

    size_t lastSize{};

    for (auto iterator = args.begin() + 2; iterator != args.end(); ++iterator) {
        lastSize = context.storage_engine.lpush(list_key, *iterator);
    }

    context.router.notify_key(list_key);

    return {.client_reply = Serializer::serializeInteger(static_cast<int64_t>(lastSize))};
}

CommandResult LrangeCommand(CommandContext& context, const CommandArgs& args) {
    const auto& list_key = args[1];

    const auto& start = std::stoi(std::string(args[2]));
    const auto& stop = std::stoi(std::string(args[3]));

    const auto listItems = context.storage_engine.lrange(
        list_key, start, stop
    );

    return {.client_reply = Serializer::serializeArray(listItems)};
}

CommandResult LlenCommand(CommandContext& context, const CommandArgs& args) {
    const auto& list_key = args[1];

    return {.client_reply = Serializer::serializeInteger(static_cast<int64_t>(context.storage_engine.llen(list_key)))};
}

CommandResult LpopCommand(CommandContext& context, const CommandArgs& args) {
    const auto& list_key = args[1];

    if (args.size() == 3) {
        const auto& num_of_elements = std::stoi(std::string(args[2]));

        const auto& multiple_elements = context.storage_engine.lpop(list_key, num_of_elements);

        return {.client_reply = Serializer::serializeArray(multiple_elements)};
    }

    const auto single_element = context.storage_engine.lpop(list_key);

    return {.client_reply = Serializer::serializeBulkString(single_element)};
}

CommandResult BlpopCommand(CommandContext& context, const CommandArgs& args) {
    const std::string list_key(args[1]);

    double timeout {};
    try {
        timeout = std::stod(std::string(args[2]));
    } catch (const std::exception&) {
        return {.client_reply = "-ERR timeout is not a float\r\n"};
    }

    if (timeout < 0) {
        return {.client_reply = "-ERR timeout is negative\r\n"};
    }

    // Careful: capture the engine (which outlives the command), not the context
    auto& storage_engine = context.storage_engine;

    auto callback = [&storage_engine, list_key]() -> CommandResult {
        auto result = storage_engine.lpop(list_key);
        if (!result) return {};
        return {.client_reply = Serializer::serializeArray({list_key, *result})};
    };

    // try to execute the callback immediately to see if the requested data is available
    if (auto result = callback(); result.client_reply) {
        return result;
    }

    std::optional<std::chrono::system_clock::time_point> deadline {};

    // timeout 0 means wait forever
    if (timeout > 0) {
        deadline = std::chrono::system_clock::now()
            + std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::duration<double>(timeout));
    }

    std::vector<std::string> watched_keys {list_key};
    auto on_timeout = [] { return Serializer::nullArray; };
    auto client = std::make_shared<BlockedClient>(
        context.client_fd, watched_keys, deadline, on_timeout, callback, false
    );
    context.router.block_client(client);

    // no immediate reply, the response is delivered by notify_key or tick
    return {};
}

void register_list_commands(CommandRouter& router) {
    router.register_command("RPUSH", 3, 99, &RpushCommand);
    router.register_command("LPUSH", 3, 99, &LpushCommand);
    router.register_command("LRANGE", 4, 4, &LrangeCommand);
    router.register_command("LLEN", 2, 2, &LlenCommand);
    router.register_command("LPOP", 2, 3, &LpopCommand);
    router.register_command("BLPOP", 3, 3, &BlpopCommand);
}
