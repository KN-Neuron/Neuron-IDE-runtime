#include <gtest/gtest.h>

#include <limits>
#include <vector>

#include "ecs/Query.hpp"

namespace {

struct Position : ecs::Component {
    int x = 0;
};

int freeSystemRuns = 0;

void freeSystem(ecs::Scene& /*scene*/) { ++freeSystemRuns; }

TEST(EcsSystemTest, RunsByPriorityThenRegistrationOrder) {
    ecs::Scene       scene;
    std::vector<int> order;
    const auto record = [&order](int value) { return [&order, value] { order.push_back(value); }; };
    scene.addSystem(ecs::SystemPhase::Update, 10, record(3));
    scene.addSystem(ecs::SystemPhase::Update, std::numeric_limits<int>::min(), record(1));
    scene.addSystem(ecs::SystemPhase::Update, 0, record(2));
    scene.addSystem(ecs::SystemPhase::Update, 10, record(4));

    scene.runPhase(ecs::SystemPhase::Update);

    EXPECT_EQ(order, (std::vector<int>{1, 2, 3, 4}));
}

TEST(EcsSystemTest, RunsOnlyTheRequestedPhase) {
    ecs::Scene scene;
    int        runs = 0;
    scene.addSystem(ecs::SystemPhase::Render, 0, [&runs] { ++runs; });

    scene.runPhase(ecs::SystemPhase::Update);
    EXPECT_EQ(runs, 0);

    scene.runPhase(ecs::SystemPhase::Render);
    EXPECT_EQ(runs, 1);
}

TEST(EcsSystemTest, AcceptsAFreeFunction) {
    ecs::Scene scene;
    freeSystemRuns = 0;
    scene.addSystem(ecs::SystemPhase::Update, 0, freeSystem);

    scene.runPhase(ecs::SystemPhase::Update);

    EXPECT_EQ(freeSystemRuns, 1);
}

TEST(EcsSystemTest, InjectsAQueryAndTheScene) {
    ecs::Scene scene;
    scene.createEntity(Position{});
    scene.addSystem(ecs::SystemPhase::Update, 0,
                    [&scene](ecs::Query<Position> query, ecs::Scene& injected) {
                        EXPECT_EQ(&injected, &scene);
                        for (const auto& [entity, position] : query) {
                            ++position->x;
                        }
                    });

    scene.runPhase(ecs::SystemPhase::Update);

    auto [query] = scene.fetch<ecs::Query<Position>>();
    ASSERT_EQ(query.size(), 1U);
    EXPECT_EQ(std::get<1>(*query.begin())->x, 1);
}

TEST(EcsSystemTest, ASystemCanAddAnother) {
    ecs::Scene scene;
    int        added = 0;
    scene.addSystem(ecs::SystemPhase::Update, 0, [&added](ecs::Scene& current) {
        if (added == 0) {
            current.addSystem(ecs::SystemPhase::Update, 1, [&added] { ++added; });
        }
    });

    scene.runPhase(ecs::SystemPhase::Update);

    EXPECT_EQ(added, 1);
}

}  // namespace
