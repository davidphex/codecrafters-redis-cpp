//
// Created by david on 11/27/26.
//

#ifndef REDIS_STARTER_CPP_COMMANDROUTER_H
#define REDIS_STARTER_CPP_COMMANDROUTER_H
#include <algorithm>
#include <deque>
#include <functional>
#include <list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <absl/log/log.h>

#include "network/ReplicationState.h"
#include "storage/StorageEngine.h"

using CommandArgs = std::span<const std::string>;

/**
 * A command handler either returns an immediate reply, or std::nullopt when it
 * has taken over responsibility for replying later (BLPOP blocking a client).
 * The int parameter is the file descriptor of the requesting connection.
 */
using CommandHandler = std::function<std::optional<std::string>(StorageEngine&, CommandArgs, int)>;

using CommandCallback = std::function<std::optional<std::string>()>;

struct CommandSpec {
    size_t min_args;
    size_t max_args;
    CommandHandler handler;
};

struct BlockedClient {
    int fd; // Identifies the blocked client
    std::vector<std::string> watched_keys;
    std::optional<std::chrono::system_clock::time_point> deadline; // std::nullopt = timeout 0 (wait forever)
    std::string timeout_reply;
    CommandCallback callback; // the function to execute for fetching data
    bool resolved=false;
};

struct ClientState {
    bool in_multi = false;
    bool watched_key_dirty = false;
    std::unordered_set<std::string> watched_keys;
    //std::vector<CommandArgs> queued_commands;
};

class CommandRouter {
public:
    // Pushes a reply to an arbitrary connection (owned by the Server)
    using DeliveryFunc = std::function<void(int fd, const std::string& reply)>;

    explicit CommandRouter(StorageEngine& storage_engine, ReplicationState& replication_state ):
        storage_engine_(storage_engine), replication_state_(replication_state)
    {
        register_defaults();

        storage_engine_.set_on_key_modified([this](std::string_view key) {
            LOG(INFO) << "Trying to mark key " << key;
            mark_watched_key_dirty(key);
        });
    }

    void set_delivery_callback(DeliveryFunc func) {
        delivery_ = std::move(func);
    }

    void register_command(std::string name, size_t min_args, size_t max_args, CommandHandler handler) {
        commands_.emplace(
            to_upper(name),
            CommandSpec{
                min_args,
                max_args,
                std::move(handler)
            }
        );
    }

    std::optional<std::string> execute(CommandArgs args, int fd) {
        if (args.empty()) {
            return "-ERR empty command\r\n";
        }

        // 1. Redis commands are case-insensitive ("get" == "GET")
        std::string cmd = to_upper(args[0]);

        auto it = commands_.find(cmd);
        if (it == commands_.end()) {
            return "-ERR unknown command '" + std::string(args[0]) + "'\r\n";
        }

        // 2. Centralized arity check
        const auto& spec = it->second;
        if (args.size() < spec.min_args || args.size() > spec.max_args) {
            return "-ERR wrong number of arguments for '" + cmd + "' command\r\n";
        }

        // Check if there's a command queue for the client and the command isn't a transaction context command (EXEC, DISCARD, etc.)
        if (auto queue_it = command_queues_.find(fd); !is_transaction_context_command(cmd)  && queue_it != command_queues_.end()) {

            if (cmd == "WATCH")
                return Serializer::serializeSimpleError("ERR WATCH inside MULTI is not allowed");

            // if there's a queue, don't execute the command, queue it
            std::vector<std::string> owned_args(args.begin(), args.end());

            auto task = [this, owned_args = std::move(owned_args), fd, &spec]() -> std::optional<std::string> {
                return std::invoke(spec.handler, storage_engine_, owned_args, fd);
            };

            command_queues_[fd].emplace_back(std::move(task));

            return Serializer::serializeSimpleString("QUEUED");
        }
        // 3. Dispatch to the handler

        LOG(INFO) << "Executing command " << cmd;

        return spec.handler(storage_engine_, args, fd);
    }

    /**
     * Expires blocked clients whose timeout has elapsed, replying with a null array.
     * Should be called regularly from the event loop.
     */
    void tick();

    /**
     * Drops any blocked-client entries for a connection that is going away,
     * so replies are never queued to a closed (or reused) fd.
     */
    void on_client_closed(int fd);

private:
    void register_defaults();

    void block_client(std::shared_ptr<BlockedClient> client);
    void unblock_client(std::shared_ptr<BlockedClient> client);
    void notify_key(const std::string& key);

    void create_queue(int fd);

    static bool is_transaction_context_command(std::string_view);

    void mark_watched_key_dirty(std::string_view);

    void deliver(int fd, const std::string& reply);

    static std::string to_upper(std::string_view sv) {
        std::string out(sv);
        std::transform(out.begin(), out.end(), out.begin(), ::toupper);
        return out;
    }

    StorageEngine& storage_engine_;
    ReplicationState& replication_state_;

    std::unordered_map<std::string, CommandSpec> commands_;


    std::unordered_map<std::string, std::list<std::shared_ptr<BlockedClient>>> blocked_by_key_;
    std::unordered_map<int, std::shared_ptr<BlockedClient>> blocked_by_fd_;

    std::unordered_map<int, std::list<CommandCallback>> command_queues_;

    std::unordered_map<int, ClientState> clients_;
    std::unordered_map<std::string, std::unordered_set<int>> watched_keys_;

    DeliveryFunc delivery_;
};


#endif //REDIS_STARTER_CPP_COMMANDROUTER_H
