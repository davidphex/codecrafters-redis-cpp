//
// Created by david on 12/18/26.
//

#include "ServerCommands.h"

#include "resp/Serializer.h"

std::optional<std::string> PingCommand(CommandContext& context, const CommandArgs& args) {
    return Serializer::serializeSimpleString("PONG");
}

std::optional<std::string> EchoCommand(CommandContext& context, const CommandArgs& args) {
    return Serializer::serializeBulkString(args[1]);
}

std::optional<std::string> TypeCommand(CommandContext& context, const CommandArgs& args) {
    const auto& key = args[1];

    auto type_name = context.storage_engine.type(key);

    if (!type_name.has_value()) {
        return Serializer::serializeSimpleString("none");
    }

    return Serializer::serializeSimpleString(type_name.value().data());
}

std::optional<std::string> InfoCommand(CommandContext& context, const CommandArgs& args) {
    const auto& section = args[1];

    if (section!="replication")
        return "";

    return Serializer::serialize(context.replication_state);
}

std::optional<std::string> ReplConfCommand(CommandContext& context, const CommandArgs& args) {
    return Serializer::serializeSimpleString("OK");
}

std::optional<std::string> PsyncCommand(CommandContext &context, const CommandArgs &args) {
    std::ostringstream result;

    result << "FULLRESYNC " << context.replication_state.master_replid() << " " << 0;

    return Serializer::serializeSimpleString(result.str());
}

void register_server_commands(CommandRouter& router) {
    router.register_command("PING", 1, 2, &PingCommand);
    router.register_command("ECHO", 2, 2, &EchoCommand);
    router.register_command("TYPE", 2, 2, &TypeCommand);
    router.register_command("INFO", 2, 2, &InfoCommand);
    router.register_command("REPLCONF", 3, 3, &ReplConfCommand);
    router.register_command("PSYNC", 3, 3, &PsyncCommand);
}
