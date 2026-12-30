#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

#include "ecs/Common.hpp"
#include "ecs/SlotMap.hpp"

namespace {

using ecs::Entity;

TEST(EcsSlotMapTest, DefaultKeyIsNullAndInvalid) {
    const ecs::SlotMap<Entity, void> map;
    EXPECT_TRUE(Entity{}.is_null());
    EXPECT_FALSE(map.is_valid(Entity{}));
}

TEST(EcsSlotMapTest, CreatesDistinctValidKeys) {
    ecs::SlotMap<Entity, void> map;
    const Entity               first  = map.create();
    const Entity               second = map.create();

    EXPECT_NE(first, second);
    EXPECT_TRUE(map.is_valid(first));
    EXPECT_TRUE(map.is_valid(second));
    EXPECT_EQ(map.size(), 2U);
}

TEST(EcsSlotMapTest, ErasedKeyStaysInvalidAfterItsSlotIsReused) {
    ecs::SlotMap<Entity, void> map;
    const Entity               old = map.create();

    EXPECT_TRUE(map.erase(old));
    EXPECT_FALSE(map.erase(old));

    const Entity reused = map.create();
    EXPECT_EQ(reused.index, old.index);
    EXPECT_NE(reused.generation, old.generation);
    EXPECT_FALSE(map.is_valid(old));
    EXPECT_TRUE(map.is_valid(reused));
}

TEST(EcsSlotMapTest, ErasingKeepsTheOtherValuesReachable) {
    ecs::SlotMap<Entity, std::string> map;
    const Entity                      first  = map.emplace("first");
    const Entity                      second = map.emplace("second");
    const Entity                      third  = map.emplace("third");

    EXPECT_TRUE(map.erase(first));

    EXPECT_EQ(map.get(first), nullptr);
    ASSERT_NE(map.get(second), nullptr);
    ASSERT_NE(map.get(third), nullptr);
    EXPECT_EQ(*map.get(second), "second");
    EXPECT_EQ(*map.get(third), "third");
    EXPECT_EQ(map.keys().size(), 2U);
}

TEST(EcsSecondaryMapTest, ReplacesTheValueOfTheSameKey) {
    ecs::SecondaryMap<Entity, std::string> map;
    const Entity                           key{0, 0};

    map.emplace(key, "old");
    map.emplace(key, "new");

    EXPECT_EQ(map.size(), 1U);
    ASSERT_NE(map.get(key), nullptr);
    EXPECT_EQ(*map.get(key), "new");
    EXPECT_EQ(map.data().size(), 1U);
}

TEST(EcsSecondaryMapTest, NewGenerationTakesOverTheEntry) {
    ecs::SecondaryMap<Entity, std::string> map;
    const Entity                           old{0, 0};
    const Entity                           reused{0, 1};

    map.emplace(old, "old");
    map.emplace(reused, "new");

    EXPECT_EQ(map.size(), 1U);
    EXPECT_FALSE(map.contains(old));
    EXPECT_EQ(map.getRaw(old), nullptr);
    EXPECT_NE(map.getRaw(reused), nullptr);
}

TEST(EcsSecondaryMapTest, RemovingKeepsTheOtherValuesReachable) {
    ecs::SecondaryMap<Entity, int> map;
    const Entity                   first{0, 0};
    const Entity                   second{5, 0};

    map.emplace(first, 1);
    map.emplace(second, 2);
    map.remove(first);
    map.remove(first);

    EXPECT_EQ(map.size(), 1U);
    ASSERT_NE(map.get(second), nullptr);
    EXPECT_EQ(*map.get(second), 2);
}

TEST(EcsSecondaryMapTest, RejectsANullKey) {
    ecs::SecondaryMap<Entity, int> map;
    EXPECT_THROW(map.emplace(Entity{}, 1), std::invalid_argument);
}

}  // namespace
