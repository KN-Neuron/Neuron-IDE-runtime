#include <gtest/gtest.h>

#include <stdexcept>
#include <vector>

#include "ecs/Query.hpp"
#include "ecs/Stream.hpp"

namespace {

struct Hit {
    int points = 0;
};

struct Score {
    int total = 0;
};

struct Scorer : ecs::Component {
    static void initialize(ecs::Scene& scene) {
        scene.resources().insert(Score{});
        auto [hits] = scene.fetch<ecs::Stream<Hit>>();
        hits.listen(
            [&scene](const Hit& hit) { scene.resources().get<Score>().total += hit.points; });
    }
};

TEST(EcsStreamTest, CallsListenersImmediatelyInOrder) {
    ecs::Stream<int> stream;
    std::vector<int> calls;
    stream.listen([&calls](int value) { calls.push_back(value); });
    stream.listen([&calls](int value) { calls.push_back(value * 10); });

    stream.fire(1);

    EXPECT_EQ(calls, (std::vector<int>{1, 10}));
}

TEST(EcsStreamTest, AListenerAddedWhileFiringWaitsForTheNextFire) {
    ecs::Stream<int> stream;
    int              added = 0;
    stream.listen([&stream, &added](int) {
        // Enough to make the container allocate while this listener runs.
        for (int i = 0; i < 100; ++i) {
            stream.listen([&added](int) { ++added; });
        }
    });

    stream.fire(0);
    EXPECT_EQ(added, 0);

    stream.fire(0);
    EXPECT_EQ(added, 100);
}

TEST(EcsStreamTest, UnlistenStopsTheCalls) {
    ecs::Stream<int> stream;
    int              calls = 0;
    const auto       id    = stream.listen([&calls](int) { ++calls; });

    EXPECT_TRUE(stream.unlisten(id));
    EXPECT_FALSE(stream.unlisten(id));
    stream.fire(0);

    EXPECT_EQ(calls, 0);
}

TEST(EcsStreamTest, ListenersCanBeRemovedWhileFiring) {
    ecs::Stream<int>             stream;
    ecs::Stream<int>::ListenerId self   = 0;
    ecs::Stream<int>::ListenerId later  = 0;
    int                          first  = 0;
    int                          second = 0;
    self                                = stream.listen([&](int) {
        ++first;
        EXPECT_TRUE(stream.unlisten(self));
        EXPECT_TRUE(stream.unlisten(later));
        stream.fire(0);
    });
    later                               = stream.listen([&second](int) { ++second; });

    stream.fire(0);
    stream.fire(0);

    EXPECT_EQ(first, 1);
    EXPECT_EQ(second, 0);
}

TEST(EcsStreamTest, StillRemovesListenersAfterOneThrows) {
    ecs::Stream<int> stream;
    const auto       id = stream.listen([](int) { throw std::runtime_error("listener"); });

    EXPECT_THROW(stream.fire(0), std::runtime_error);
    EXPECT_TRUE(stream.unlisten(id));
    EXPECT_NO_THROW(stream.fire(0));
}

TEST(EcsStreamTest, AComponentCanListenFromInitialize) {
    ecs::Scene scene;
    scene.createEntity(Scorer{});
    scene.createEntity(Scorer{});
    scene.addSystem(ecs::SystemPhase::Update, 0, [](ecs::Stream<Hit>& hits) { hits.fire({5}); });

    scene.runPhase(ecs::SystemPhase::Update);

    EXPECT_EQ(scene.resources().get<Score>().total, 5);
}

}  // namespace
