#include <gtest/gtest.h>

#include <limits>
#include <vector>

#include "ecs/Event.hpp"

namespace {

struct Hit {
    int points = 0;
};

void runFrame(ecs::Scene& scene) {
    scene.runPhase(ecs::SystemPhase::PreUpdate);
    scene.runPhase(ecs::SystemPhase::Update);
}

std::vector<int> read(ecs::Scene& scene) {
    auto [reader] = scene.fetch<ecs::EventReader<Hit>>();
    std::vector<int> points;
    for (const Hit& hit : reader) {
        points.push_back(hit.points);
    }
    return points;
}

TEST(EcsEventTest, IsReadableDuringTheNextFrameOnly) {
    ecs::Scene scene;
    auto [writer] = scene.fetch<ecs::EventWriter<Hit>>();
    writer.send({1});
    writer.send({2});
    EXPECT_TRUE(read(scene).empty());

    runFrame(scene);
    EXPECT_EQ(read(scene), (std::vector<int>{1, 2}));

    runFrame(scene);
    EXPECT_TRUE(read(scene).empty());
}

TEST(EcsEventTest, RegisteringAgainSwapsOnlyOncePerFrame) {
    ecs::Scene scene;
    scene.registerEvents<Hit, int>();
    scene.registerEvents<Hit>();
    auto [writer] = scene.fetch<ecs::EventWriter<Hit>>();
    writer.send({1});

    runFrame(scene);

    EXPECT_EQ(read(scene), std::vector<int>{1});
}

TEST(EcsEventTest, SwapsBeforeEveryPreUpdateSystem) {
    ecs::Scene       scene;
    std::vector<int> seen;
    scene.addSystem(ecs::SystemPhase::PreUpdate, std::numeric_limits<int>::min(),
                    [&seen](ecs::EventReader<Hit> reader) {
                        for (const Hit& hit : reader) {
                            seen.push_back(hit.points);
                        }
                    });
    scene.addSystem(ecs::SystemPhase::Update, 0,
                    [](ecs::EventWriter<Hit> writer) { writer.send({7}); });

    runFrame(scene);
    EXPECT_TRUE(seen.empty());

    runFrame(scene);
    EXPECT_EQ(seen, std::vector<int>{7});
}

}  // namespace
