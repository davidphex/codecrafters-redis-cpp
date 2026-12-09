//
// Created by david on 12/9/26.
//

#include <gtest/gtest.h>
#include "storage/StorageEngine.h"

TEST(StreamTest, XReadReturnsEntriesStrictlyAfterId) {
    // Arrange
    StorageEngine storage;
    storage.xadd("mystream", "1-0", {{"temp", "20"}});
    storage.xadd("mystream", "2-0", {{"temp", "25"}});

    // Act
    auto entries = storage.xread("mystream", "1-0");

    // Assert
    ASSERT_EQ(entries.size(), 1);
    EXPECT_EQ(entries[0]->id.to_string(), "2-0");
}
