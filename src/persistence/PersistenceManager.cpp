//
// Created by david on 12/22/26.
//

#include "PersistenceManager.h"

#include <fstream>

#include "rdb.h"
#include "RdbReader.h"

void PersistenceManager::create_empty_rdb(const std::string& path) {

    std::cout << "Creating empty db..." << std::endl;

    std::ifstream src("./empty.rdb", std::ios::binary);
    std::ofstream dst(path, std::ios::binary);

    dst << src.rdbuf();
}

void PersistenceManager::load(StorageEngine &db) {

    std::ifstream in(db_file_path_, std::ios::binary);

    if (!in)
        throw std::runtime_error("Could not open file!");

    std::vector<uint8_t> data {
        std::istreambuf_iterator<char>(in),
        std::istreambuf_iterator<char>(),
    };

    if (data.empty()) {
        std::cout << db_file_path_ << std::endl;
        throw std::runtime_error("Empty RDB file!");
    }

    std::cout << "Starting to read RDB" << std::endl;

    RdbReader reader{std::move(data)};

    // Verify the Header Section
    // 52 45 44 49 53 30 30 31 31 REDIS0011

    std::string header = reader.read_raw_string(9);

    if (header != "REDIS0011") {
        throw std::runtime_error("The header section of the RDB is not valid! Header: " + header);
    }
    std::optional<TimePoint> pending_expiry;
    uint64_t current_db = 0;

    while (reader.remaining() > 0) {
        const uint8_t byte = reader.read_byte();

        switch (byte) {
            case rdb::kOpAux:
                (void)reader.read_string(); // aux key
                (void)reader.read_string(); // aux value
                break;
            case rdb::kOpSelectDb:
                current_db = reader.read_length().value;
                break;
            case rdb::kOpResizeDb:
                (void)reader.read_length(); // total db keys hint
                (void)reader.read_length(); // keys with expiry hint
                break;
            case rdb::kOpExpireTimeS: {
                const uint32_t seconds = reader.read_u32_le();
                pending_expiry = TimePoint{std::chrono::seconds{seconds}};
                break;
            }
            case rdb::kOpExpireTimeMs: {
                const uint64_t ms = reader.read_u64_le();
                pending_expiry = TimePoint{
                    std::chrono::duration_cast<std::chrono::system_clock::duration>(
                        std::chrono::milliseconds{ms}
                    )
                };
                break;
            }
            case rdb::kOpEof:
                std::cout << "Successfully read the RDB file." << std::endl;
                return; // trailing 8-byte CRC64 can be checked here later
            case rdb::kTypeString: {
                const auto expiry = std::exchange(pending_expiry, std::nullopt);
                std::string key = reader.read_string();
                std::string val = reader.read_string();

                if (current_db == 0 && (!expiry || *expiry > std::chrono::system_clock::now())) {
                    std::cout << "Inserted key " << key << " value " << val << std::endl;

                    if (!expiry.has_value()) {
                        db.set(std::move(key), std::move(val), std::nullopt);
                    } else {
                        db.set(std::move(key), std::move(val), *expiry);
                    }

                }
                break;
            }
            default:
                std::cerr << byte << std::endl;
                throw std::runtime_error("Unsupported RDB opcode or value type");
        }
    }

}
