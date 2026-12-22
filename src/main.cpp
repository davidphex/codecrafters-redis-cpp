#include <filesystem>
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
ABSL_FLAG(std::string, dir, "./", "The directory where the RDB file should be saved");
ABSL_FLAG(std::string, dbfilename, "dump.rdb", "The name of the RDB file");

ServerConfig load_server_config(int argc, char **argv) {
    absl::ParseCommandLine(argc, argv);

    const int SERVER_PORT = absl::GetFlag(FLAGS_port);

    std::string raw_replicaof = absl::GetFlag(FLAGS_replicaof);

    std::filesystem::path dir {absl::GetFlag(FLAGS_dir)};
    std::string dbfilename = absl::GetFlag(FLAGS_dbfilename);

    std::optional<std::pair<std::string, int>> replicaof;

    if (!std::filesystem::is_directory((dir))) {
        throw std::runtime_error("Invalid directory for the RDB file!");
    }

    // if the RDB file doesn't exist, create it
    if (
        const auto file_path = PersistenceManager::get_rdb_file_path(dir,dbfilename);
        !std::filesystem::is_regular_file(file_path)
    ) {
        std::cout << "RDB file not found: creating " << file_path;
        PersistenceManager::create_empty_rdb(file_path);
    } else {
        std::cout << "RDB file found " << file_path << ", continuing";
    }

    if (!raw_replicaof.empty()) {
        std::vector<std::string> parts = absl::StrSplit(raw_replicaof, ' ', absl::SkipEmpty());
        int master_port = 0;
        if (parts.size() == 2 && absl::SimpleAtoi(parts[1], &master_port)) {
            replicaof = std::make_pair(parts[0], master_port);
        }
    }

    return ServerConfig{
        .port = SERVER_PORT,
        .replicaof = std::move(replicaof),
        .dir = std::move(dir),
        .dbfilename = std::move(dbfilename)
    };
}

int main(int argc, char **argv) {
    // Flush after every std::cout / std::cerr
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;


    absl::InitializeLog();

    ServerConfig server_config = load_server_config(argc, argv);
    ReplicationState replication_state {server_config};
    PersistenceManager persistence_manager (server_config);
    ReplicaRegistry replica_registry;
    StorageEngine storage_engine;
    CommandRouter command_router(persistence_manager, storage_engine, replication_state, replica_registry);

    // test load the storage engine with db contents
    persistence_manager.load(storage_engine);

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
                auto execution_result = command_router.execute(
                    parsed_command->cmd, conn.fd(), parsed_command->raw_cmd_bytes
                );

                if (execution_result.client_reply) {
                    conn.queue_response(*execution_result.client_reply);
                }

                // propagate the command to the replicas
                if (execution_result.replica_broadcast) {
                    auto replicas = replica_registry.get_replicas_fd();

                    for (const auto fd : replicas) {
                        server.send_to_fd(fd, *execution_result.replica_broadcast);
                    }

                    if (!replicas.empty()) {
                        replication_state.acknowledge_command(
                            execution_result.replica_broadcast->size()
                        );

                        if (execution_result.is_write) {
                            replication_state.mark_write_offset();
                        }
                    }
                }
            }
        },
        [&](Connection& master_conn) {
            // handle master data conn
            while (auto parsed_command = Parser::parseCommand(master_conn.read_buffer())) {
                // std::nullopt reply means the command (BLPOP) took over
                // responsibility for responding later

                auto execution_result = command_router.execute(
                  parsed_command->cmd, master_conn.fd(), parsed_command->raw_cmd_bytes
                );

                // Acknowledge every command from the master, even if the reply is std::nullopt
                replication_state.acknowledge_command(parsed_command->raw_cmd_bytes.size());

                if (execution_result.client_reply && CommandRouter::should_reply_to_master(parsed_command->cmd)) {
                    std::cout << "GOT replconf getack command, response required!" << std::endl;
                    send_all(master_conn.fd(), *execution_result.client_reply);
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
