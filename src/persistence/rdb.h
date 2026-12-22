//
// Created by david on 12/22/26.
//

#ifndef REDIS_CORE_STARTER_CPP_RDB_H
#define REDIS_CORE_STARTER_CPP_RDB_H
#include <cstdint>

namespace rdb {
    constexpr uint8_t kOpAux          = 0xFA; // metadata key + value (2 strings)
    constexpr uint8_t kOpResizeDb     = 0xFB; // hash table sizes (2 lengths)
    constexpr uint8_t kOpExpireTimeMs = 0xFC; // 8-byte LE unix ms
    constexpr uint8_t kOpExpireTimeS  = 0xFD; // 4-byte LE unix seconds
    constexpr uint8_t kOpSelectDb     = 0xFE; // length-encoded db index
    constexpr uint8_t kOpEof          = 0xFF; // followed by 8-byte CRC64 (v5+)

    constexpr uint8_t kTypeString     = 0x00;

    constexpr uint8_t kLen32Bit       = 0x80; // 4-byte BE length
    constexpr uint8_t kLen64Bit       = 0x81; // 8-byte BE length

    constexpr uint8_t kEncInt8        = 0;    // 1-byte signed int
    constexpr uint8_t kEncInt16       = 1;    // 2-byte LE signed int
    constexpr uint8_t kEncInt32       = 2;    // 4-byte LE signed int
    constexpr uint8_t kEncLzf         = 3;    // compressed string
}

#endif //REDIS_CORE_STARTER_CPP_RDB_H
