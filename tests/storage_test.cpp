//
// Created by david on 12/9/26.
//

#include <gtest/gtest.h>

#include "storage/StorageEngine.h"


TEST(SetTest, SetWithExpiry) {
    // Check if expiry time is set accordingly
    // Arrange
    StorageEngine storage {};

    storage.set("apples", "bananas", std::optional<std::chrono::milliseconds>(1000));

    // Act
    auto initial = storage.get("apples");

    std::this_thread::sleep_for(std::chrono::milliseconds(2000));

    auto after = storage.get("apples");

    // Assert
    ASSERT_TRUE(initial.has_value());
    ASSERT_FALSE(after->has_value());
}

TEST(SetTest, SetOverwritesExistingKey) {
    // Check if set overwrites an existing key

    // Arrange
    StorageEngine storage {};

    storage.set("apples", "bananas");
    storage.set("apples", "blueberries");

    // Act
    auto value = storage.get("apples");

    // Assert
    ASSERT_TRUE(value.has_value());

    EXPECT_EQ(std::get<RedisString>(**value), std::string("blueberries"));
}

TEST(IncrTest, IncrementNonExistingKey) {
    StorageEngine storage {};

    // Act

    auto value = storage.incr("test_key");

    // Assert
    ASSERT_TRUE(value.has_value());
    EXPECT_EQ(**value, 1);
}

TEST(IncrTest, NormalIncrement) {
    StorageEngine storage {};

    storage.set("test_key", "1");

    auto value = storage.incr("test_key");

    ASSERT_TRUE(value.has_value());
    EXPECT_EQ(**value, 2);
}