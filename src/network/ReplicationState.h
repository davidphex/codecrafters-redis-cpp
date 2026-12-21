//
// Created by david on 12/12/26.
//

#ifndef REDIS_CORE_STARTER_CPP_REPLICATIONSTATE_H
#define REDIS_CORE_STARTER_CPP_REPLICATIONSTATE_H
#include <string>
#include <iostream>

#include "ServerConfig.h"

enum class ServerRole { Master, Slave };

class ReplicationState {
public:
    explicit ReplicationState(const ServerConfig& config)
        : role_(config.replicaof.has_value() ? ServerRole::Slave : ServerRole::Master),
        master_replid_("8371b4fb1155b71f4a04d3e1bc3e18c4a990aeeb"),
        master_repl_offset_(0),
        repl_offset_(0),
        server_port_(config.port)
    {
        if (config.replicaof) {
            master_ip_ = config.replicaof->first == "localhost" ? "127.0.0.1" : config.replicaof->first;
            master_port_ = config.replicaof->second;

            std::cout << "MASTER IP: " << master_ip_ << std::endl;
        }
    }

    [[nodiscard]] bool is_replica() const {
        return role_ == ServerRole::Slave;
    }

    [[nodiscard]] std::string_view role_str() const {
        return role_ == ServerRole::Master ? "master" : "slave";
    }

    [[nodiscard]] ServerRole role() const {
        return role_;
    }

    [[nodiscard]] std::string master_replid() const {
        return master_replid_;
    }

    [[nodiscard]] int master_repl_offset() const {
        return master_repl_offset_;
    }

    [[nodiscard]] std::string master_ip() const {
        return master_ip_;
    }

    [[nodiscard]] int master_port() const {
        return master_port_;
    }

    [[nodiscard]] int server_port() const {
        return server_port_;
    }

    void acknowledge_command(size_t args_size)  {
        repl_offset_ += args_size;
    }

    [[nodiscard]] size_t repl_offset() const {
        return repl_offset_;
    }

    [[nodiscard]] auto last_write_offset() const {
        return last_write_offset_;
    }

    void mark_write_offset() { last_write_offset_ = repl_offset_; }

private:
    ServerRole role_;
    std::string master_replid_;
    int master_repl_offset_;

    size_t repl_offset_;
    size_t last_write_offset_ = 0;

    std::string master_ip_;
    int master_port_;

    int server_port_;
};


#endif //REDIS_CORE_STARTER_CPP_REPLICATIONSTATE_H
