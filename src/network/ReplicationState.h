//
// Created by david on 12/12/26.
//

#ifndef REDIS_CORE_STARTER_CPP_REPLICATIONSTATE_H
#define REDIS_CORE_STARTER_CPP_REPLICATIONSTATE_H
#include <string>

#include "ServerConfig.h"

enum class ServerRole { Master, Slave };

class ReplicationState {
public:
    explicit ReplicationState(const ServerConfig& config)
        : role_(config.replicaof.has_value() ? ServerRole::Slave : ServerRole::Master),
        master_replid_("8371b4fb1155b71f4a04d3e1bc3e18c4a990aeeb"),
        master_repl_offset_(0) {
        if (config.replicaof) {
            master_ip_ = config.replicaof->first;
            master_port_ = config.replicaof->second;
        }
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

private:
    ServerRole role_;
    std::string master_replid_;
    int master_repl_offset_;

    std::string master_ip_;
    int master_port_;
};


#endif //REDIS_CORE_STARTER_CPP_REPLICATIONSTATE_H
