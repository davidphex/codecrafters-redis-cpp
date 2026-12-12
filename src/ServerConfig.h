//
// Created by david on 12/12/26.
//

#ifndef REDIS_CORE_STARTER_CPP_SERVERCONFIG_H
#define REDIS_CORE_STARTER_CPP_SERVERCONFIG_H
#include <optional>
#include <string>
#include <utility>

struct ServerConfig {
    int port;
    std::optional<std::pair<std::string, int>> replicaof;
};

#endif //REDIS_CORE_STARTER_CPP_SERVERCONFIG_H
