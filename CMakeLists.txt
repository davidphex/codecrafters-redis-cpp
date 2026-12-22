cmake_minimum_required(VERSION 3.13)

project(redis_core-starter-cpp)

set(CMAKE_CXX_STANDARD 23) # Enable the C++23 standard
set(THREADS_PREFER_PTHREAD_FLAG ON)

find_package(Threads REQUIRED)
find_package(asio CONFIG REQUIRED)
find_package(absl CONFIG REQUIRED)

add_library(redis_core
        src/CommandRouter.h
        src/CommandRouter.cpp
        src/network/Connection.cpp
        src/network/Connection.h
        src/network/Poller.h
        src/network/Poller.cpp
        src/network/Server.h
        src/network/Server.cpp
        src/network/Socket.h
        src/network/Socket.cpp
        src/resp/Parser.h
        src/resp/Parser.cpp
        src/resp/Serializer.h
        src/resp/Serializer.cpp
        src/storage/RedisObject.h
        src/storage/StorageEngine.cpp
        src/storage/StorageEngine.h
        src/storage/Stream.h
        src/storage/Stream.cpp
        src/network/ReplicationState.h
        src/ServerConfig.h
        src/commands/ListCommands.cpp
        src/commands/ListCommands.h
        src/commands/ServerCommands.cpp
        src/commands/ServerCommands.h
        src/commands/StreamCommands.cpp
        src/commands/StreamCommands.h
        src/commands/StringCommands.cpp
        src/commands/StringCommands.h
        src/commands/TransactionCommands.cpp
        src/commands/TransactionCommands.h
        src/network/ReplicaRegistry.cpp
        src/network/ReplicaRegistry.h
        src/persistence/PersistenceManager.h
        src/persistence/PersistenceManager.cpp
        src/persistence/RdbReader.cpp
        src/persistence/RdbReader.h
        src/persistence/RdbWriter.cpp
        src/persistence/RdbWriter.h
        src/persistence/rdb.h
)

target_include_directories(redis_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(redis_core PUBLIC
        absl::log
        absl::log_initialize
        absl::flags
        absl::flags_parse
)
target_link_libraries(redis_core PRIVATE asio asio::asio)
target_link_libraries(redis_core PRIVATE Threads::Threads)

add_executable(redis src/main.cpp)
target_link_libraries(redis PRIVATE redis_core)

find_package(GTest CONFIG REQUIRED)

enable_testing()
add_executable(redis_tests tests/stream_test.cpp tests/storage_test.cpp)
target_link_libraries(redis_tests PRIVATE redis_core GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(redis_tests)

