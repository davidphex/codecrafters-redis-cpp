//
// Created by david on 12/18/26.
//

#include "TransactionCommands.h"

#include <absl/log/log.h>

#include "resp/Serializer.h"

CommandResult MultiCommand(CommandContext& context, const CommandArgs& args) {
    context.router.create_queue(context.client_fd);

    return {.client_reply = Serializer::serializeSimpleString("OK")};
}

CommandResult ExecCommand(CommandContext& context, const CommandArgs& args) {
    auto& router = context.router;
    const int fd = context.client_fd;

    // Check if there's a queue for the client
    if (!router.has_queue(fd))
        return {.client_reply = Serializer::serializeSimpleError("ERR EXEC without MULTI")};

    // If any keys that the client was WATCHING were modified, abort the transaction
    if (router.has_dirty_watches(fd)) {
        // discard the queued commands and clear the watched keys
        router.clear_queue(fd);
        router.unwatch_all(fd);

        return {.client_reply = Serializer::nullArray};
    }

    std::string result {};

    std::vector<std::string> fun_responses {};

    // Take the queue out of the router and invoke all its commands
    for (auto &func : router.extract_queue(fd)) {
        auto r = std::invoke(func);

        if (!r.client_reply) continue;

        fun_responses.emplace_back(*r.client_reply);
    }

    if (fun_responses.empty()) {
        result = Serializer::emptyArray;
    } else {
        result = Serializer::serializeRespArray(fun_responses);
    }

    return {.client_reply = std::move(result)};
}

CommandResult DiscardCommand(CommandContext& context, const CommandArgs& args) {
    auto& router = context.router;
    const int fd = context.client_fd;

    if (!router.has_queue(fd))
        return {.client_reply = Serializer::serializeSimpleError("ERR DISCARD without MULTI")};

    // if the client had a command queue, remove it
    router.clear_queue(fd);

    // clear the watched keys
    router.unwatch_all(fd);

    return {.client_reply = Serializer::serializeSimpleString("OK")};
}

CommandResult WatchCommand(CommandContext& context, const CommandArgs& args) {
    // Copy all the keys given as args into the client's watch set
    context.router.watch_keys(context.client_fd, args.subspan(1));

    return {.client_reply = Serializer::serializeSimpleString("OK")};
}

CommandResult UnwatchCommand(CommandContext& context, const CommandArgs& args) {
    if (!context.router.unwatch_all(context.client_fd)) {
        LOG(INFO) << "Client " << context.client_fd << " doesn't watch any keys.";
    }

    return {.client_reply = Serializer::serializeSimpleString("OK")};
}

void register_transaction_commands(CommandRouter& router) {
    router.register_command("MULTI", 1, 1, &MultiCommand);
    router.register_command("EXEC", 1, 1, &ExecCommand);
    router.register_command("DISCARD", 1, 1, &DiscardCommand);
    router.register_command("WATCH", 2, 99, &WatchCommand);
    router.register_command("UNWATCH", 1, 1, &UnwatchCommand);
}
