//
// Created by david on 11/26/26.
//

#include "Serializer.h"

#include <sstream>

std::string Serializer::serializeBulkString(const std::optional<std::string_view> &str) {
    std::ostringstream oss;

    if (!str.has_value()) {
        oss << nullBulkString;

        return oss.str();
    }

    oss << "$" << str.value().length() << "\r\n";
    oss << str.value() << "\r\n";

    return oss.str();
}

std::string Serializer::serializeSimpleString(const std::string& str) {
    std::ostringstream oss;

    oss << "+" << str << "\r\n";

    return oss.str();
}

std::string Serializer::serializeInteger(const int64_t integer) {
    std::ostringstream oss;

    // :[<-|+>]<value>\r\n

    oss << ":" << integer << "\r\n";

    return oss.str();
}

std::string Serializer::serializeArray(const RespValue& value) {
    return std::visit([](const auto& arg) -> std::string {
        using T = std::decay_t<decltype(arg)>;

        if constexpr (std::is_same_v<T, std::string>) {
            return serializeBulkString(arg);
        } else {
            std::ostringstream oss;
            oss << "*" << arg.size() << "\r\n";

            for (const auto& member : arg) {
                oss << serializeArray(member);
            }

            return oss.str();
        }
    }, value.data);
}

std::string Serializer::serializeArray(const std::vector<std::string> &elements) {
    std::ostringstream oss {};

    if (elements.empty()) {
        oss << "*0\r\n";

        return oss.str();
    }

    oss << "*" << elements.size() << "\r\n";
    for (const auto & element : elements) {
        oss << serializeBulkString(element);
    }

    return oss.str();
}

std::string Serializer::serializeRespArray(const std::vector<std::string> &elements) {
    std::ostringstream oss {};

    if (elements.empty()) {
        oss << "*0\r\n";

        return oss.str();
    }

    oss << "*" << elements.size() << "\r\n";
    for (const auto & element : elements) {
        oss << element;
    }

    return oss.str();
}

std::string Serializer::serializeNullArray() {
    return std::string(nullArray);
}

std::string Serializer::serialize(const ReplicationState &replication_state) {

    std::ostringstream oss {};

    oss << "# Replication\n";
    oss << "role:" << replication_state.role_str();
    oss << "master_replid:" << replication_state.master_replid();
    oss << "master_repl_offset:" << replication_state.master_repl_offset();

    return serializeBulkString(oss.str());

}

std::string Serializer::serializeSimpleError(const std::string &err) {
    std::ostringstream oss;

    oss << "-" << err << "\r\n";

    return oss.str();
}
