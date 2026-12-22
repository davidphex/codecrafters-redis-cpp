//
// Created by david on 12/22/26.
//

#ifndef REDIS_CORE_STARTER_CPP_PERSISTENCEMANAGER_H
#define REDIS_CORE_STARTER_CPP_PERSISTENCEMANAGER_H
#include <string>

#include "ServerConfig.h"


class PersistenceManager {
public:
    explicit PersistenceManager(const ServerConfig& config)
    : dbfilename_(config.dbfilename), dir_(config.dir)
    {}

    [[nodiscard]] std::string dbfilename() const {
        return dbfilename_;
    }

    [[nodiscard]] std::string dir() const {
        return dir_;
    }

private:
    std::string dbfilename_;
    std::string dir_;
};


#endif //REDIS_CORE_STARTER_CPP_PERSISTENCEMANAGER_H
