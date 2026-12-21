#include <iostream>
#include <string>

#include "absl/log/initialize.h"
#include "absl/log/log.h"

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"

#include "absl/strings/str_split.h"
#include "absl/strings/numbers.h"

#include "CommandRouter.h"
#include "commands/ListCommands.h"
#include "commands/ServerCommands.h"
#include "commands/StreamCommands.h"
#include "commands/StringCommands.h"
#include "commands/TransactionCommands.h"
#include "network/Connection.h"
#include "network/ReplicaRegistry.h"
#include "network/ReplicationState.h"
#include "network/Server.h"
#include "storage/StorageEngine.h"
#include "resp/Parser.h"

ABSL_FLAG(int, port, 6379, "The port the redis server should run on");
ABSL_FLAG(std::string, replicaof, "", "The master server the instance should connect to");

ServerConfig load_server_config(int argc, char **argv) {
    absl::ParseCommandLine(argc, argv);

    const int SERVER_PORT = absl::GetFlag(FLAGS_port);

    std::string raw_replicaof = absl::GetFlag(FLAGS_replicaof);

    std::optional<std::pair<std::string, int>> replicaof;

    if (!raw_replicaof.empty()) {
        std::vector<std::string> parts = absl::StrSplit(raw_replicaof, ' ', absl::SkipEmpty());
        int master_port = 0;
        if (parts.size() == 2 && absl::SimpleAtoi(parts[1], &master_port)) {
            replicaof = std::make_pair(parts[0], master_port);
        }
    }

    return ServerConfig{
        .port = SERVER_PORT,
        .replicaof = std::move(replicaof)
    };
}

int main(int argc, char **argv) {
    // Flush after every std::cout / std::cerr
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;


    absl::InitializeLog();

    ServerConfig server_config = load_server_config(argc, argv);
    ReplicationState replication_state {server_config};
    ReplicaRegistry replica_registry;
    StorageEngine storage_engine;
    CommandRouter command_router(storage_engine, replication_state, replica_registry);

    // Register the command families with the router
    register_server_commands(command_router);
    register_string_commands(command_router);
    register_list_commands(command_router);
    register_stream_commands(command_router);
    register_transaction_commands(command_router);

    std::cout << "Server starting on port " << server_config.port << std::endl;

    Server server(server_config.port,
        // OnDataCallback: parse all complete RESP commands in conn.read_buffer()
        [&](Connection& conn) {
            while (auto parsed_command = Parser::parseCommand(conn.read_buffer())) {
                // std::nullopt reply means the command (BLPOP) took over
                // responsibility for responding later
                auto cmd = parsed_command->cmd;

                if (auto reply = command_router.execute(cmd, conn.fd())) {
                    // If command is a write command, and it was successful, propagate the command to the replicas
                    if (CommandRouter::is_write_command(cmd))
                        for (const auto fd : replica_registry.get_replicas_fd()) {
                            server.send_to_fd(fd, parsed_command->raw_cmd_bytes);
                        }

                    conn.queue_response(*reply);
                }
            }
        },
        [&](Connection& master_conn) {
            // handle master data conn
            while (auto parsed_command = Parser::parseCommand(master_conn.read_buffer())) {
                // std::nullopt reply means the command (BLPOP) took over
                // responsibility for responding later
                auto cmd = parsed_command->cmd;

                if (auto reply = command_router.execute(cmd, master_conn.fd())) {
                    // avoid sending reply

                    // add the command bytes to the offset of the replica
                    replication_state.acknowledge_command(parsed_command->raw_cmd_bytes.size());

                    if (CommandRouter::should_reply_to_master(cmd)) {
                        std::cout << "GOT replconf getack command, response required!" << std::endl;

                        //master_conn.queue_response(*reply);
                        send_all(master_conn.fd(), *reply);
                    }
                }
            }
        },
        // OnTickCallback: expire blocked BLPOP clients that hit their timeout
        [&]() {
            command_router.tick();
        },
        replication_state
    );

  // Let the router push deferred replies (BLPOP unblocking / timeout) to any connection
  command_router.set_delivery_callback([&](int fd, const std::string& reply) {
      server.send_to_fd(fd, reply);
  });

  // Drop blocked-client entries when a connection goes away,
  // so replies are never queued to a closed or reused fd
  server.set_on_close_callback([&](int fd) {
      replica_registry.remove_replica(fd);
      command_router.on_client_closed(fd);
  });

  server.run();

  return 0;
}
