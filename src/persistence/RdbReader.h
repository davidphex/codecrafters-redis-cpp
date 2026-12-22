//
// Created by david on 12/22/26.
//

#ifndef REDIS_CORE_STARTER_CPP_RDBREADER_H
#define REDIS_CORE_STARTER_CPP_RDBREADER_H
#include <cstdint>
#include <string>
#include <utility>
#include <vector>


struct DecodedLength {
    uint64_t value = 0;
    bool is_encoded = false;
};

class RdbReader {
public:

    explicit RdbReader(std::vector<uint8_t> buffer): buffer_(std::move(buffer)) {}

    DecodedLength read_length();

    std::string read_string();

    std::string read_raw_string(size_t len);

    uint8_t read_byte();

    uint32_t read_u32_be();
    uint64_t read_u64_be();

    uint16_t read_u16_le();
    uint32_t read_u32_le();
    uint64_t read_u64_le();

    [[nodiscard]] size_t remaining() const {
        return buffer_.size() - pos_;
    }

    [[nodiscard]] size_t pos() const {
        return pos_;
    }

private:
    std::vector<uint8_t> buffer_;
    size_t pos_ {0};
};


#endif //REDIS_CORE_STARTER_CPP_RDBREADER_H
