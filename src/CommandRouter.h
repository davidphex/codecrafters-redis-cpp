//
// Created by david on 11/27/26.
//

#ifndef REDIS_STARTER_CPP_COMMANDROUTER_H
#define REDIS_STARTER_CPP_COMMANDROUTER_H
#include <algorithm>
#include <chrono>
#include <deque>
#include <functional>
#include <list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <absl/log/log.h>

#include "network/ReplicaRegistry.h"
#include "network/ReplicationState.h"
#include "resp/Serializer.h"
#include "persistence/PersistenceManager.h"
#include "storage/StorageEngine.h"

static const std::unordered_set<std::string> REPLY_NEEDED {"REPLCONF GETACK"};
static const std::unordered_set<std::string> WRITE_COMMAND {"SET", "DEL"};

class CommandRouter;

using CommandArgs = std::span<const std::string>;

/**
 * Everything a command handler needs to do its job.
 * Built by the router on every call to execute().
 */
struct CommandContext {
    PersistenceManager& persistence_manager;
    StorageEngine& storage_engine;
    ReplicationState& replication_state;
    ReplicaRegistry& replica_registry;
    CommandRouter& router;
    int client_fd;
    std::string raw_command_bytes;
};

struct CommandResult {
    std::optional<std::string> client_reply;
    std::optional<std::string> replica_broadcast;
    bool is_write = false;
};

/**
 * A command handler either returns an immediate reply, or std::nullopt when it
 * has taken over responsibility for replying later (BLPOP blocking a client).
 */
using CommandHandler = std::function<CommandResult(CommandContext&, const CommandArgs&)>;

using CommandCallback = std::function<CommandResult()>;

struct CommandSpec {
    size_t min_args;
    size_t max_args;
    CommandHandler handler;
};

struct BlockedClient {
    int fd; // Identifies the blocked client
    std::vector<std::string> watched_keys;
    std::optional<std::chrono::system_clock::time_point> deadline; // std::nullopt = timeout 0 (wait forever)
    std::function<std::string()> on_timeout;
    CommandCallback callback; // the function to execute for fetching data
    bool resolved=false;
};

struct ClientState {
    bool in_multi = false;
    bool watched_key_dirty = false;
    std::unordered_set<std::string> watched_keys;
    //std::vector<CommandArgs> queued_commands;
};

/**
 * Routes incoming commands to registered handlers and owns the cross-command
 * state they share: blocked clients (BLPOP/XREAD), transaction queues (MULTI)
 * and watched keys (WATCH).
 *
 * Command definitions themselves live in src/commands/* and are attached via
 * register_command() (usually through a register_<family>_commands helper).
 */
class CommandRouter {
public:
    // Pushes a reply to an arbitrary connection (owned by the Server)
    using DeliveryFunc = std::function<void(int fd, const std::string& reply)>;

    explicit CommandRouter(PersistenceManager& persistence_manager, StorageEngine& storage_engine, ReplicationState& replication_state, ReplicaRegistry& replica_registry ):
        persistence_manager_(persistence_manager), storage_engine_(storage_engine), replication_state_(replication_state), replica_registry_(replica_registry)
    {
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

    CommandResult execute(CommandArgs args, int fd, std::string raw_command_bytes) {
        if (args.empty()) {
            return {.client_reply = "-ERR empty command\r\n"};
        }

        // 1. Redis commands are case-insensitive ("get" == "GET")
        std::string cmd = to_upper(args[0]);

        auto it = commands_.find(cmd);
        if (it == commands_.end()) {
            return {.client_reply = "-ERR unknown command '" + std::string(args[0]) + "'\r\n"};
        }

        // 2. Centralized arity check
        const auto& spec = it->second;
        if (args.size() < spec.min_args || args.size() > spec.max_args) {
            return {.client_reply="-ERR wrong number of arguments for '" + cmd + "' command\r\n"};
        }

        // Check if there's a command queue for the client and the command isn't a transaction context command (EXEC, DISCARD, etc.)
        if (auto queue_it = command_queues_.find(fd); !is_transaction_context_command(cmd)  && queue_it != command_queues_.end()) {

            if (cmd == "WATCH")
                return {.client_reply = Serializer::serializeSimpleError("ERR WATCH inside MULTI is not allowed")};

            // if there's a queue, don't execute the command, queue it
            std::vector<std::string> owned_args(args.begin(), args.end());

            auto task = [this, owned_args = std::move(owned_args), fd, &spec]() {
                CommandContext context {
                    .persistence_manager = persistence_manager_,
                    .storage_engine = storage_engine_,
                    .replication_state = replication_state_,
                    .replica_registry = replica_registry_,
                    .router = *this,
                    .client_fd = fd
                };
                return spec.handler(context, owned_args);
            };

            command_queues_[fd].emplace_back(std::move(task));

            return {.client_reply = Serializer::serializeSimpleString("QUEUED")};
        }
        // 3. Dispatch to the handler

        LOG(INFO) << "Executing command " << cmd;

        CommandContext context {
            .persistence_manager =persistence_manager_,
            .storage_engine = storage_engine_,
            .replication_state = replication_state_,
            .replica_registry = replica_registry_,
            .router = *this,
            .client_fd = fd,
            .raw_command_bytes = std::move(raw_command_bytes)
        };
        return spec.handler(context, args);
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

    // wakes up clients waiting on WAIT command
    void notify_replica_ack();

    // --- Helpers for blocking commands (BLPOP, XREAD BLOCK) ---

    // Wakes up clients blocked on `key`, giving them a chance to run their callback
    void notify_key(const std::string& key);

    // Registers a client as blocked; its reply is delivered by notify_key() or tick()
    void block_client(std::shared_ptr<BlockedClient> client);

    // --- Helpers for transaction commands (MULTI, EXEC, DISCARD) ---

    void create_queue(int fd);
    bool has_queue(int fd) const;

    // Removes the queue for the client, if any
    void clear_queue(int fd);

    // Moves the queue out of the router and removes the entry
    std::list<CommandCallback> extract_queue(int fd);

    // --- Helpers for WATCH / UNWATCH ---

    void watch_keys(int fd, std::span<const std::string> keys);

    // Drops all watched keys for the client; false if it wasn't watching anything
    bool unwatch_all(int fd);

    // True if any key watched by this client was modified since it watched it
    bool has_dirty_watches(int fd) const;

    static bool should_reply_to_master(const CommandArgs args) {
        if (args[0] == "REPLCONF" && args[1] == "GETACK") return true;
        return false;
        //return REPLY_NEEDED.contains(args.front());
    }

    static bool is_write_command(const CommandArgs args) {
        return WRITE_COMMAND.contains(args.front());
    }
private:

    void unblock_client(std::shared_ptr<BlockedClient> client);

    static bool is_transaction_context_command(std::string_view);

    void mark_watched_key_dirty(std::string_view);

    void deliver(int fd, const std::string& reply);

    static std::string to_upper(std::string_view sv) {
        std::string out(sv);
        std::transform(out.begin(), out.end(), out.begin(), ::toupper);
        return out;
    }

    PersistenceManager& persistence_manager_;
    StorageEngine& storage_engine_;
    ReplicationState& replication_state_;
    ReplicaRegistry& replica_registry_;

    std::unordered_map<std::string, CommandSpec> commands_;


    std::unordered_map<std::string, std::list<std::shared_ptr<BlockedClient>>> blocked_by_key_;
    std::unordered_map<int, std::shared_ptr<BlockedClient>> blocked_by_fd_;

    std::unordered_map<int, std::list<CommandCallback>> command_queues_;

    std::unordered_map<int, ClientState> clients_;
    std::unordered_map<std::string, std::unordered_set<int>> watched_keys_;

    DeliveryFunc delivery_;
};


#endif //REDIS_STARTER_CPP_COMMANDROUTER_H
