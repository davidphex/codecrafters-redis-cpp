//
// Created by david on 12/18/26.
//

#include "ServerCommands.h"

#include "resp/Serializer.h"

#include "absl/strings/escaping.h"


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
    if (absl::AsciiStrToUpper(args[1])=="GETACK") {
        auto offset = context.replication_state.repl_offset();
        return Serializer::serializeArray({"REPLCONF", "ACK", absl::StrCat(offset)});
    }
    return Serializer::serializeSimpleString("OK");
}

std::optional<std::string> PsyncCommand(CommandContext &context, const CommandArgs &args) {
    std::ostringstream result;

    result << "FULLRESYNC " << context.replication_state.master_replid() << " " << 0;

    auto fullresync = Serializer::serializeSimpleString(result.str());

    auto empty_rdb = "524544495330303131fa0972656469732d76657205372e322e30fa0a72656469732d62697473c040fa056374696d65c26d08bc65fa08757365642d6d656dc2b0c41000fa08616f662d62617365c000fff06e3bfec0ff5aa2";
    std::string decoded_rdb;
    std::string rdb_resp;

    if (absl::HexStringToBytes(empty_rdb, &decoded_rdb)) {
        rdb_resp = Serializer::serializeBulkString(decoded_rdb);
        // remove trailing \r\n
        if (rdb_resp.ends_with("\r\n")) {
            rdb_resp.resize(rdb_resp.size() - 2);
        }
    } else {
        std::cerr << "Error while decoding empty RDB!" << std::endl;
    }

    context.router.register_replica(context.client_fd, {});

    return fullresync + rdb_resp;
}

std::optional<std::string> WaitCommand(CommandContext& context, const CommandArgs& args) {

    int num_of_replicas;
    if (!absl::SimpleAtoi(args[1], &num_of_replicas))
        std::cerr << "Error while converting num of replicas from string to int!" << std::endl;

    int raw_timeout;
    if (!absl::SimpleAtoi(args[2], &raw_timeout))
        std::cerr << "Error while converting timeout from string to int!" << std::endl;

    std::chrono::milliseconds timeout(raw_timeout);

    return Serializer::serializeInteger(static_cast<int>(context.router.num_of_replicas()));

}

void register_server_commands(CommandRouter& router) {
    router.register_command("PING", 1, 2, &PingCommand);
    router.register_command("ECHO", 2, 2, &EchoCommand);
    router.register_command("TYPE", 2, 2, &TypeCommand);
    router.register_command("INFO", 2, 2, &InfoCommand);
    router.register_command("REPLCONF", 3, 3, &ReplConfCommand);
    router.register_command("PSYNC", 3, 3, &PsyncCommand);
    router.register_command("WAIT", 3, 3, &WaitCommand);
}
