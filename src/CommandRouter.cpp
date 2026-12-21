//
// Created by david on 11/27/26.
//

#include "CommandRouter.h"

#include <chrono>
#include <iostream>
#include <ranges>
#include <set>
#include <absl/log/log.h>

#include "resp/Serializer.h"

void CommandRouter::create_queue(int fd) {
    auto it = command_queues_.find(fd);

    if (it != command_queues_.end()) {
        // fd already has a command queue, return
        return;
    }

    command_queues_.insert({fd, {}});
}

bool CommandRouter::has_queue(int fd) const {
    return command_queues_.contains(fd);
}

void CommandRouter::clear_queue(int fd) {
    command_queues_.erase(fd);
}

std::list<CommandCallback> CommandRouter::extract_queue(int fd) {
    auto it = command_queues_.find(fd);

    if (it == command_queues_.end()) {
        return {};
    }

    std::list<CommandCallback> queue;
    queue.swap(it->second);
    command_queues_.erase(it);

    return queue;
}

void CommandRouter::watch_keys(int fd, std::span<const std::string> keys) {
    auto& state = clients_[fd];

    // update the watched_keys_ reverse map as well
    for (const auto& key : keys) {
        state.watched_keys.insert(key);
        watched_keys_[key].insert(fd);
    }
}

bool CommandRouter::unwatch_all(int fd) {
    auto it = clients_.find(fd);

    if (it == clients_.end()) {
        return false;
    }

    for (auto& key : it->second.watched_keys)
        watched_keys_[key].erase(fd);

    clients_.erase(it);

    return true;
}

bool CommandRouter::has_dirty_watches(int fd) const {
    auto it = clients_.find(fd);
    return it != clients_.end() && it->second.watched_key_dirty;
}

void CommandRouter::block_client(std::shared_ptr<BlockedClient> client) {

    // fd o(1) lookup for client closed event
    blocked_by_fd_.insert({
        client->fd,
        client
    });

    for (auto &key : client->watched_keys) {
        std::cout << "Watched key: " << key << std::endl;
        //std::cerr << "Watching for key " << key << std::endl;
        if (!blocked_by_key_.contains(key)){
            blocked_by_key_.insert({key, {client}});
            std::cout << "Appended client to existent key " << key << std::endl;
        } else {
            blocked_by_key_[key].push_back(client);
            std::cout << "Pushed client " << key << std::endl;
        }
    }

}

void CommandRouter::unblock_client(std::shared_ptr<BlockedClient> client) {
    client->resolved = true;

    for (auto &key: client->watched_keys) {
        // removed client from each key list
        std::erase(blocked_by_key_[key], client);

        if (blocked_by_key_[key].empty()) {
            blocked_by_key_.erase(key);
        }
    }

    blocked_by_fd_.erase(client->fd);
}

void CommandRouter::notify_key(const std::string& key) {
    auto key_it = blocked_by_key_.find(key);

    // key doesn't have blocked clients
    if (key_it == blocked_by_key_.end()) {
        std::cerr << "NOTIFY_KEY: Key " << key  << " not existent.";
        return;
    }

    std::cerr << "Resolving clients on " << key << std::endl;

    for (auto it = key_it->second.begin(); it != key_it->second.end(); ) {
        // try to execute callback function and check if returns something

        std::cout << "Trying to resolve " << it->get()->fd << std::endl;

        auto client = *it++;

        if (client->resolved) {
            std::cout << "Client " << client->fd << " already resolved" << std::endl;
            continue;
        }

        // if there's a response, deliver it and unblock the client
        if (auto reply = client->callback().client_reply) {
            std::cout << "Serving client " << client->fd << std::endl;
            deliver(client->fd, *reply);
            unblock_client(client);
        } else {
            std::cout << "Client " << client->fd << " still remains blocked" << std::endl;
        }

    }
}

bool CommandRouter::is_transaction_context_command(std::string_view cmd) {
    return cmd == "EXEC" || cmd == "DISCARD";
}

void CommandRouter::mark_watched_key_dirty(std::string_view key) {
    // invalid key
    if (key.empty()) {
        return;
    }


    LOG(INFO) << "Marking key " << key;

    auto it = watched_keys_.find(std::string(key));

    if (it == watched_keys_.end()) {
        LOG(INFO) << "Key " << key << " isn't being watched currently.";
        return; // Key isn't currently watched
    }

    for (auto fd : it->second) {
        clients_.at(fd).watched_key_dirty = true;
        LOG(INFO) << "Marked watched_key_dirty for client " << fd;
    }
}


void CommandRouter::tick() {
    const auto now = std::chrono::system_clock::now();

    std::vector<std::shared_ptr<BlockedClient>> expired_clients {};


    // Mark the expired clients
    for (auto it = blocked_by_fd_.begin(); it!=blocked_by_fd_.end(); ) {

        auto client = *(it++);

        // timeout has expired, return the timeout reply string
        if (client.second->deadline.has_value() and now >= client.second->deadline.value()) {

            const auto timeout_reply = client.second->on_timeout();

            std::cerr << "Timeout for client " << client.second->fd << ", delivering timeout reply: " << timeout_reply << std::endl;
            deliver(client.first, timeout_reply);

            unblock_client(client.second);
        }
    }


}

void CommandRouter::on_client_closed(int fd) {
    if (auto it = blocked_by_fd_.find(fd); it != blocked_by_fd_.end()) {
        unblock_client(it->second);
    }

    if (auto it = command_queues_.find(fd); it != command_queues_.end()) {
        // if the client had a command queue, remove it
        command_queues_.erase(fd);
    }

    // remove client from clients_ and cleanup watched keys

    if (auto it = clients_.find(fd); it != clients_.end()) {

        for (auto &key : it->second.watched_keys) {
            watched_keys_.at(key).erase(fd);
        }

        clients_.erase(fd);

    }
}

void CommandRouter::notify_replica_ack() {
    std::vector<std::pair<int, std::string>> ready;

    std::erase_if(blocked_by_fd_, [&](const auto& entry) {
        const auto& [fd, client] = entry;
        if (!client->watched_keys.empty() || !client->callback) {
            return false; // Skip key-based blockers like BLPOP
        }
        if (auto reply = client->callback().client_reply) {
            ready.emplace_back(fd, std::move(*reply));
            return true;
        }
        return false;
    });

    for (auto& [fd, reply] : ready) {
        deliver(fd, reply);
    }
}

void CommandRouter::deliver(int fd, const std::string& reply) {
    if (delivery_) {
        delivery_(fd, reply);
    } else {
        std::cerr << "No delivery callback, dropped reply for fd " << fd << std::endl;
    }
}
