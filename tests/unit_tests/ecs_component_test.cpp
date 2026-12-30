#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

#include "ecs/Scene.hpp"

namespace {

struct Position : ecs::Component {
    int x = 7;
};

struct Velocity : ecs::Component {
    int x = 0;
};

struct Scripted : ecs::Component {
    std::string id;
    int*        initializations = nullptr;

    void initialize(ecs::Scene& /*scene*/) const {
        if (initializations != nullptr) {
            ++*initializations;
        }
    }
};

struct Named : ecs::Component {
    std::string id = "from field";
    std::string name;

    [[nodiscard]] std::string componentId() const { return name; }
};

struct Body : ecs::Component {
    using Requires = ecs::Requirements<Position>;
};

struct Player : ecs::Component {
    using Requires = ecs::Requirements<Body, Velocity>;
};

struct Pong;

struct Ping : ecs::Component {
    using Requires = ecs::Requirements<Pong>;
};

struct Pong : ecs::Component {
    using Requires = ecs::Requirements<Ping>;
};

struct Fixed : ecs::Component {
    int value = 0;

    [[nodiscard]] static std::string componentId() { return "fixed"; }
};

struct NeedsFixed : ecs::Component {
    using Requires = ecs::Requirements<Fixed>;
};

static_assert(!ecs::ComponentType<int>);
static_assert(!ecs::ComponentType<ecs::Component>);
static_assert(ecs::TypeKeyedComponent<Position>);
static_assert(!ecs::TypeKeyedComponent<Scripted>);
static_assert(!ecs::TypeKeyedComponent<Named>);

TEST(EcsComponentTest, CreatesAnEntityWithComponents) {
    ecs::Scene        scene;
    const ecs::Entity entity = scene.createEntity(Position{.x = 1}, Velocity{.x = 2});

    ASSERT_NE(scene.components().get<Position>(entity), nullptr);
    ASSERT_NE(scene.components().get<Velocity>(entity), nullptr);
    EXPECT_EQ(scene.components().get<Position>(entity)->x, 1);
    EXPECT_EQ(scene.components().get<Velocity>(entity)->x, 2);
}

TEST(EcsComponentTest, AddingAgainReplacesTheComponent) {
    ecs::Scene        scene;
    const ecs::Entity entity = scene.createEntity(Position{.x = 1});

    scene.addComponent(entity, Position{.x = 2});

    EXPECT_EQ(scene.components().get<Position>(entity)->x, 2);
}

TEST(EcsComponentTest, MissingComponentIsNull) {
    ecs::Scene        scene;
    const ecs::Entity entity = scene.createEntity();

    EXPECT_EQ(scene.components().get<Position>(entity), nullptr);
}

TEST(EcsComponentTest, RejectsAnUnknownEntity) {
    ecs::Scene scene;
    EXPECT_THROW(scene.addComponent<Position>(ecs::Entity{}), std::invalid_argument);
}

TEST(EcsComponentTest, InitializesOncePerStringId) {
    ecs::Scene scene;
    int        initializations = 0;

    const ecs::Entity first  = scene.createEntity();
    const ecs::Entity second = scene.createEntity();
    scene.addComponent(first, Scripted{.id = "a", .initializations = &initializations});
    scene.addComponent(second, Scripted{.id = "a", .initializations = &initializations});
    scene.addComponent(first, Scripted{.id = "b", .initializations = &initializations});

    EXPECT_EQ(initializations, 2);
    EXPECT_NE(scene.components().get<Scripted>(first, "b"), nullptr);
    EXPECT_EQ(scene.components().get<Scripted>(second, "b"), nullptr);
    EXPECT_EQ(scene.components().query<Scripted>("a").size(), 2U);
    EXPECT_TRUE(scene.components().query<Scripted>("unknown").empty());
}

TEST(EcsComponentTest, IdFunctionWinsOverIdField) {
    ecs::Scene        scene;
    const ecs::Entity entity = scene.createEntity();
    Named             named;
    named.name = "from function";

    scene.addComponent(entity, named);

    EXPECT_NE(scene.components().get<Named>(entity, "from function"), nullptr);
    EXPECT_EQ(scene.components().get<Named>(entity, "from field"), nullptr);
}

TEST(EcsComponentTest, RejectsAnEmptyId) {
    ecs::Scene        scene;
    const ecs::Entity entity = scene.createEntity();

    EXPECT_THROW(scene.addComponent<Scripted>(entity), std::invalid_argument);
}

TEST(EcsComponentTest, RejectsAnIdUsedByAnotherType) {
    ecs::Scene        scene;
    const ecs::Entity entity = scene.createEntity();
    scene.addComponent(entity, Scripted{.id = "shared"});
    Named named;
    named.name = "shared";

    EXPECT_THROW(scene.addComponent(entity, named), std::invalid_argument);
}

TEST(EcsQueryTest, FindsOnlyEntitiesWithEveryType) {
    ecs::Scene        scene;
    const ecs::Entity moving = scene.createEntity(Position{}, Velocity{});
    scene.createEntity(Position{});
    scene.createEntity(Velocity{});

    const auto matches = scene.components().query<Position, Velocity>();

    ASSERT_EQ(matches.size(), 1U);
    EXPECT_EQ(std::get<0>(matches.front()), moving);
}

TEST(EcsQueryTest, IsEmptyForATypeNeverAdded) {
    ecs::Scene scene;
    EXPECT_TRUE(scene.components().query<Position>().empty());
}

TEST(EcsRequirementTest, AddsRequirementsTransitively) {
    ecs::Scene        scene;
    const ecs::Entity entity = scene.createEntity(Player{});

    EXPECT_NE(scene.components().get<Body>(entity), nullptr);
    EXPECT_NE(scene.components().get<Velocity>(entity), nullptr);
    ASSERT_NE(scene.components().get<Position>(entity), nullptr);
    EXPECT_EQ(scene.components().get<Position>(entity)->x, 7);
}

TEST(EcsRequirementTest, KeepsAnExistingComponent) {
    ecs::Scene        scene;
    const ecs::Entity entity = scene.createEntity(Position{.x = 1});

    scene.addComponent<Player>(entity);

    EXPECT_EQ(scene.components().get<Position>(entity)->x, 1);
}

TEST(EcsRequirementTest, AddsACycleOnce) {
    ecs::Scene        scene;
    const ecs::Entity entity = scene.createEntity(Ping{});

    EXPECT_NE(scene.components().get<Ping>(entity), nullptr);
    EXPECT_NE(scene.components().get<Pong>(entity), nullptr);
}

TEST(EcsRequirementTest, KeepsAnExistingStringKeyedComponent) {
    ecs::Scene        scene;
    const ecs::Entity entity = scene.createEntity(NeedsFixed{});
    ASSERT_NE(scene.components().get<Fixed>(entity, "fixed"), nullptr);
    scene.components().get<Fixed>(entity, "fixed")->value = 3;

    scene.addComponent<NeedsFixed>(entity);

    EXPECT_EQ(scene.components().get<Fixed>(entity, "fixed")->value, 3);
}

}  // namespace
