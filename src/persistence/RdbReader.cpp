//
// Created by david on 12/22/26.
//

#include "RdbReader.h"

#include <stdexcept>

#include "rdb.h"

DecodedLength RdbReader::read_length() {
    const uint8_t first = read_byte();
    const uint8_t tag = first >> 6; // First 2 MSB, indicates how the length should be parsed

    if (tag == 0b00) {
        // The length is the next 6 bits
        return {static_cast<uint64_t>(first & 0x3F), false};
    }
    if (tag == 0b01) {
        // The length is the next 14 bits
        const uint8_t second = read_byte();
        return {(static_cast<uint64_t>(first & 0x3F) << 8) | second, false};
    }
    if (tag == 0b10) {
        // Discard the remaining 6 bits (the whole byte)
        // Considering the value of the byte, the length will be the next 4 bytes or 8 bytes
        if (first == rdb::kLen32Bit) return {read_u32_be(), false};
        if (first == rdb::kLen64Bit) return {read_u64_be(), false};
        throw std::runtime_error("Unsupported RDB length encoding");
    }
    // tag == 0b11: special string encoding
    // The remaining 6 bits specify a type of string encoding.
    return {static_cast<uint64_t>(first & 0x3F), true};
}

std::string RdbReader::read_string() {
    const auto [len_or_enc, is_encoded] = read_length();
    if (!is_encoded) {
        return read_raw_string(len_or_enc);
    }

    switch (len_or_enc) {
        case rdb::kEncInt8:
            return std::to_string(static_cast<int8_t>(read_byte()));
        case rdb::kEncInt16:
            return std::to_string(static_cast<int16_t>(read_u16_le()));
        case rdb::kEncInt32:
            return std::to_string(static_cast<int32_t>(read_u32_le()));
        case rdb::kEncLzf:
            throw std::runtime_error("LZF-compressed RDB strings are not supported");
        default:
            throw std::runtime_error("Unknown RDB string encoding");
    }
}

std::string RdbReader::read_raw_string(size_t len) {
    if (remaining() < len)
        throw std::runtime_error("Unexpected end of buffer");
    std::string result(reinterpret_cast<const char*>(buffer_.data() + pos_), len);
    pos_ += len;
    return result;
}

uint8_t RdbReader::read_byte() {
    if (remaining()<1)
        throw std::runtime_error("Unexpected end of buffer");
    // Consume the first byte
    const auto byte = buffer_[pos_];
    pos_ += 1;
    return byte;
}

uint32_t RdbReader::read_u32_be() {
    if (remaining() < 4)
        throw std::runtime_error("Unexpected end of buffer");

    // Big-endian
    uint32_t result = static_cast<uint32_t>(buffer_[pos_+3]) |
        (static_cast<uint32_t>(buffer_[pos_+2]) << 8) |
        (static_cast<uint32_t>(buffer_[pos_+1]) << 16) |
        (static_cast<uint32_t>(buffer_[pos_]) << 24);

    pos_+=4;
    return result;
}

uint64_t RdbReader::read_u64_be() {
    if (remaining() < 8)
        throw std::runtime_error("Unexpected end of buffer");

    // Big-endian
    uint64_t result = static_cast<uint64_t>(buffer_[pos_+7]) |
        (static_cast<uint64_t>(buffer_[pos_+6]) << 8) |
        (static_cast<uint64_t>(buffer_[pos_+5]) << 16) |
        (static_cast<uint64_t>(buffer_[pos_+4]) << 24) |
        (static_cast<uint64_t>(buffer_[pos_+3]) << 32) |
        (static_cast<uint64_t>(buffer_[pos_+2]) << 40) |
        (static_cast<uint64_t>(buffer_[pos_+1]) << 48) |
        (static_cast<uint64_t>(buffer_[pos_]) << 56);

    pos_ += 8;
    return result;
}

uint64_t RdbReader::read_u64_le() {
    if (remaining() < 8)
        throw std::runtime_error("Unexpected end of buffer");

    uint64_t result = static_cast<uint64_t>(buffer_[pos_]) |
        (static_cast<uint64_t>(buffer_[pos_+1]) << 8) |
        (static_cast<uint64_t>(buffer_[pos_+2]) << 16) |
        (static_cast<uint64_t>(buffer_[pos_+3]) << 24) |
        (static_cast<uint64_t>(buffer_[pos_+4]) << 32) |
        (static_cast<uint64_t>(buffer_[pos_+5]) << 40) |
        (static_cast<uint64_t>(buffer_[pos_+6]) << 48) |
        (static_cast<uint64_t>(buffer_[pos_+7]) << 56);

    pos_ += 8;
    return result;
}

uint16_t RdbReader::read_u16_le() {
    if (remaining() < 2)
        throw std::runtime_error("Unexpected end of buffer");

    uint16_t result = static_cast<uint16_t>(buffer_[pos_+0]) |
        (static_cast<uint16_t>(buffer_[pos_+1]) << 8);

    pos_ += 2;
    return result;
}

uint32_t RdbReader::read_u32_le() {
    if (remaining() < 4)
        throw std::runtime_error("Unexpected end of buffer");

    uint32_t result = static_cast<uint32_t>(buffer_[pos_]) |
        (static_cast<uint32_t>(buffer_[pos_+1]) << 8) |
        (static_cast<uint32_t>(buffer_[pos_+2]) << 16) |
        (static_cast<uint32_t>(buffer_[pos_+3]) << 24);

    pos_ += 4;
    return result;
}


