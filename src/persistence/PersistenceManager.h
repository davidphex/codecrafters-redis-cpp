//
// Created by david on 12/22/26.
//

#ifndef REDIS_CORE_STARTER_CPP_PERSISTENCEMANAGER_H
#define REDIS_CORE_STARTER_CPP_PERSISTENCEMANAGER_H
#include <filesystem>
#include <string>

#include "ServerConfig.h"
#include "../storage/StorageEngine.h"

using TimePoint = std::chrono::system_clock::time_point;

class PersistenceManager {
public:
    explicit PersistenceManager(const ServerConfig& config)
    : dbfilename_(config.dbfilename), dir_(config.dir) {
        db_file_path_ = get_rdb_file_path(config.dir, config.dbfilename);
    }

    static std::filesystem::path get_rdb_file_path(const std::filesystem::path& dir, const std::string& dbfilename) {
        
        const auto filename_with_extension = dbfilename.ends_with(".rdb") ? dbfilename : dbfilename + FILE_EXTENSION;

        return dir / filename_with_extension;
    }

    static void create_empty_rdb(const std::string& path);

    void load(StorageEngine& db);
    
    void save(StorageEngine& db);

    [[nodiscard]] std::string dbfilename() const {
        return dbfilename_;
    }

    [[nodiscard]] std::filesystem::path dir() const {
        return dir_;
    }


private:
    static constexpr auto FILE_EXTENSION = ".rdb";

    std::filesystem::path db_file_path_;

    std::string dbfilename_;
    std::filesystem::path dir_;
};


#endif //REDIS_CORE_STARTER_CPP_PERSISTENCEMANAGER_H
