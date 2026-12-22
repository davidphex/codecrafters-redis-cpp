//
// Created by david on 12/18/26.
//

#include "ServerCommands.h"

#include "resp/Serializer.h"

#include "absl/strings/escaping.h"


CommandResult PingCommand(CommandContext& context, const CommandArgs& args) {
    return {.client_reply = Serializer::serializeSimpleString("PONG")};
}

CommandResult EchoCommand(CommandContext& context, const CommandArgs& args) {
    return {.client_reply = Serializer::serializeBulkString(args[1])};
}

CommandResult TypeCommand(CommandContext& context, const CommandArgs& args) {
    const auto& key = args[1];

    auto type_name = context.storage_engine.type(key);

    if (!type_name.has_value()) {
        return {.client_reply = Serializer::serializeSimpleString("none")};
    }

    return {.client_reply = Serializer::serializeSimpleString(type_name.value().data())};
}

CommandResult InfoCommand(CommandContext& context, const CommandArgs& args) {
    const auto& section = args[1];

    if (section!="replication")
        return {.client_reply = ""};

    return {.client_reply = Serializer::serialize(context.replication_state)};
}

CommandResult ReplConfCommand(CommandContext& context, const CommandArgs& args) {
    if (absl::AsciiStrToUpper(args[1])=="GETACK") {
        const auto offset = context.replication_state.repl_offset();
        return {.client_reply = Serializer::serializeArray({"REPLCONF", "ACK", absl::StrCat(offset)})};
    }

    if (absl::AsciiStrToUpper(args[1])=="ACK") {
        size_t acknowledged_offset;
        if (!absl::SimpleAtoi(args[2], &acknowledged_offset))
            return {.client_reply = Serializer::serializeSimpleError("ERR while parsing the acknowledged offset!")};

        // update the replica's offset
        context.replica_registry.update_replica_offset(context.client_fd, acknowledged_offset);

        context.router.notify_replica_ack();

        // no reply needed
        return {.client_reply = std::nullopt};
    }

    return {.client_reply = Serializer::serializeSimpleString("OK")};
}

CommandResult PsyncCommand(CommandContext &context, const CommandArgs &args) {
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

    context.replica_registry.register_replica(context.client_fd);

    return {.client_reply = fullresync + rdb_resp};
}

CommandResult WaitCommand(CommandContext& context, const CommandArgs& args) {

    int num_of_replicas;
    if (!absl::SimpleAtoi(args[1], &num_of_replicas))
        return {.client_reply = Serializer::serializeSimpleError("ERR converting num of replicas from string to int")};

    int timeout;
    if (!absl::SimpleAtoi(args[2], &timeout))
        return {.client_reply = Serializer::serializeSimpleError("Error while converting timeout from string to int!")};


    // wait until num_of_replicas' offset are equal to the master_offset
    // or the timeout expires

    auto replica_registry = &context.replica_registry;

    const auto target_offset = context.replication_state.last_write_offset();

    std::cout << "Looking for " << num_of_replicas << " with offset " << target_offset << std::endl;

    auto callback = [replica_registry, num_of_replicas, target_offset] -> CommandResult {
        const auto replicas_with_offset = replica_registry->replicas_with_offset(target_offset);
        std::cout << "Found " << replicas_with_offset << " with offset " << target_offset << std::endl;
        if (replicas_with_offset < num_of_replicas) return {.client_reply = std::nullopt};
        return {.client_reply = Serializer::serializeInteger(static_cast<int>(replicas_with_offset))};
    };

    if (auto reply= callback(); reply.client_reply.has_value()) {
        return reply;
    }

    auto replica_broadcast = Serializer::serializeArray({"REPLCONF", "GETACK", "*"});

    std::optional<std::chrono::system_clock::time_point> deadline {};

    // timeout 0 means wait forever
    if (timeout > 0) {
        deadline = std::chrono::system_clock::now() + std::chrono::milliseconds(timeout);
    }

    // If the timeout expires, just return the number of replicas that have hit the offset.
    auto on_timeout = [replica_registry, target_offset] {
        const auto replicas_with_offset = replica_registry->replicas_with_offset(target_offset);
        std::cout << "Timeout! Found " << replicas_with_offset << " with offset " << target_offset << std::endl;
        return Serializer::serializeInteger(static_cast<int>(replicas_with_offset));
    };

    auto client = std::make_shared<BlockedClient>(
        context.client_fd, std::vector<std::string>{}, deadline, on_timeout, callback, false
    );
    context.router.block_client(client);


    return {.client_reply = std::nullopt, .replica_broadcast = std::move(replica_broadcast)};
}

CommandResult ConfigCommand(CommandContext& context, const CommandArgs& args) {

    if (args[1] == "GET") {
        if (absl::AsciiStrToLower(args[2]) =="dir") {
            std::vector<std::string> data {
                "dir",
                context.persistence_manager.dir()
            };

            return {
                .client_reply = Serializer::serializeArray(data)
            };
        }

        if (absl::AsciiStrToLower(args[2]) == "dbfilename") {
            std::vector<std::string> data {
                "dbfilename",
                context.persistence_manager.dbfilename()
            };

            return {
                .client_reply = Serializer::serializeArray(data)
            };
        }
    }

    return {
        .client_reply=Serializer::serializeSimpleError("ERR not implemented yet")
    };
}

CommandResult KeysCommand(CommandContext& context, const CommandArgs& args) {

    auto keys = context.storage_engine.keys();

    return {
        .client_reply = Serializer::serializeArray(keys)
    };

    return {
        .client_reply = Serializer::serializeSimpleError("ERR not implemented yet")
    };
}

void register_server_commands(CommandRouter& router) {
    router.register_command("PING", 1, 2, &PingCommand);
    router.register_command("ECHO", 2, 2, &EchoCommand);
    router.register_command("TYPE", 2, 2, &TypeCommand);
    router.register_command("INFO", 2, 2, &InfoCommand);
    router.register_command("REPLCONF", 3, 3, &ReplConfCommand);
    router.register_command("PSYNC", 3, 3, &PsyncCommand);
    router.register_command("WAIT", 3, 3, &WaitCommand);
    router.register_command("CONFIG", 3,3, &ConfigCommand);
    router.register_command("KEYS", 2,2,&KeysCommand);
}
