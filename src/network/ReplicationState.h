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
        : role_(config.replicaof.has_value() ? ServerRole::Slave : ServerRole::Master) {}

    [[nodiscard]] std::string_view role_str() const {
        return role_ == ServerRole::Master ? "master" : "slave";
    }

private:
    ServerRole role_;
};


#endif //REDIS_CORE_STARTER_CPP_REPLICATIONSTATE_H
