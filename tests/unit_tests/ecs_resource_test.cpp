#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

#include "ecs/Resource.hpp"

namespace {

struct Counter {
    int value = 0;
};

struct Scripted {
    std::string id;
    int         value = 0;
};

struct Named {
    [[nodiscard]] static std::string resourceId() { return "named"; }
};

static_assert(ecs::TypeKeyedResource<Counter>);
static_assert(!ecs::TypeKeyedResource<Scripted>);
static_assert(!ecs::TypeKeyedResource<Named>);

TEST(EcsResourceTest, StoresOneValuePerType) {
    ecs::Scene scene;
    EXPECT_FALSE(scene.resources().contains<Counter>());

    Counter& stored = scene.resources().insert(Counter{1});
    scene.resources().insert(Counter{2});

    EXPECT_TRUE(scene.resources().contains<Counter>());
    EXPECT_EQ(&scene.resources().get<Counter>(), &stored);
    EXPECT_EQ(stored.value, 2);
}

TEST(EcsResourceTest, StoresStringKeyedResourcesSeparately) {
    ecs::Scene scene;
    scene.resources().insert(Scripted{"a", 1});
    scene.resources().insert(Scripted{"b", 2});
    scene.resources().insert(Named{});

    EXPECT_EQ(scene.resources().get<Scripted>("a").value, 1);
    EXPECT_EQ(scene.resources().get<Scripted>("b").value, 2);
    EXPECT_TRUE(scene.resources().contains("named"));
}

TEST(EcsResourceTest, ThrowsForAMissingResource) {
    ecs::Scene scene;
    EXPECT_THROW(scene.resources().get<Counter>(), std::runtime_error);
    EXPECT_THROW(scene.resources().get<Scripted>("missing"), std::runtime_error);
}

TEST(EcsResourceTest, RejectsAnIdUsedByAnotherType) {
    ecs::Scene scene;
    scene.resources().insert(Scripted{"named", 1});

    EXPECT_THROW(scene.resources().insert(Named{}), std::invalid_argument);
    EXPECT_THROW(scene.resources().get<int>("named"), std::invalid_argument);
}

TEST(EcsResourceTest, RejectsAnEmptyId) {
    ecs::Scene scene;
    EXPECT_THROW(scene.resources().insert(Scripted{}), std::invalid_argument);
}

TEST(EcsResourceTest, IsInjectedIntoSystems) {
    ecs::Scene scene;
    scene.resources().insert(Counter{});
    scene.addSystem(ecs::SystemPhase::Update, 0,
                    [](ecs::Resource<Counter> counter) { ++counter->value; });

    scene.runPhase(ecs::SystemPhase::Update);

    EXPECT_EQ(scene.resources().get<Counter>().value, 1);
}

}  // namespace
