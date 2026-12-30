#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

#include "ecs/Assets.hpp"

namespace {

struct Text {
    std::string content;
};

struct Number {
    int value = 0;
};

int textLoads   = 0;
int numberLoads = 0;

struct Label : ecs::Component {
    ecs::Handle<Text> text;
};

}  // namespace

template <>
struct ecs::AssetLoader<Text> {
    using Key = std::string;

    static Text load(const Key& key) {
        ++textLoads;
        if (key == "missing") {
            throw std::runtime_error("cannot load " + key);
        }
        return {key};
    }

    static Key resolve(const Key& key) { return key.starts_with("./") ? key.substr(2) : key; }
};

// Without resolve().
template <>
struct ecs::AssetLoader<Number> {
    using Key = int;

    static Number load(const Key& key) {
        ++numberLoads;
        return {key};
    }
};

namespace {

static_assert(ecs::LoadableAsset<Text>);
static_assert(!ecs::LoadableAsset<std::string>);

class EcsAssetTest : public testing::Test {
   protected:
    void SetUp() override {
        textLoads   = 0;
        numberLoads = 0;
    }

    ecs::Scene scene;
};

TEST_F(EcsAssetTest, LoadsEachKeyOnceAndSharesIt) {
    auto [texts] = scene.fetch<ecs::AssetStore<Text>>();

    const auto first  = texts.load("a");
    const auto second = texts.load("a");
    const auto other  = texts.load("b");

    EXPECT_EQ(textLoads, 2);
    EXPECT_EQ(first, second);
    EXPECT_NE(first, other);
    EXPECT_EQ(first->content, "a");
    EXPECT_EQ((*other).content, "b");
}

TEST_F(EcsAssetTest, ResolvesKeysBeforeLookingThemUp) {
    auto [texts] = scene.fetch<ecs::AssetStore<Text>>();

    EXPECT_EQ(texts.load("./a"), texts.load("a"));
    EXPECT_EQ(textLoads, 1);
}

TEST_F(EcsAssetTest, WorksWithoutResolve) {
    auto [numbers] = scene.fetch<ecs::AssetStore<Number>>();

    EXPECT_EQ(numbers.load(4)->value, 4);
    numbers.load(4);

    EXPECT_EQ(numberLoads, 1);
}

TEST_F(EcsAssetTest, DoesNotCacheAFailedLoad) {
    auto [texts] = scene.fetch<ecs::AssetStore<Text>>();

    EXPECT_THROW(texts.load("missing"), std::runtime_error);
    EXPECT_THROW(texts.load("missing"), std::runtime_error);

    EXPECT_EQ(textLoads, 2);
}

TEST_F(EcsAssetTest, AComponentKeepsItsHandleAfterTheScene) {
    ecs::Handle<Text> kept;
    EXPECT_FALSE(kept);
    {
        ecs::Scene local;
        auto [texts]             = local.fetch<ecs::AssetStore<Text>>();
        const ecs::Entity entity = local.createEntity(Label{.text = texts.load("a")});
        kept                     = local.components().get<Label>(entity)->text;
    }

    ASSERT_TRUE(kept);
    EXPECT_EQ(kept->content, "a");
}

TEST_F(EcsAssetTest, SystemsShareTheStore) {
    ecs::Handle<Text> first;
    ecs::Handle<Text> second;
    scene.addSystem(ecs::SystemPhase::Update, 0,
                    [&first](ecs::AssetStore<Text>& texts) { first = texts.load("a"); });
    scene.addSystem(ecs::SystemPhase::Update, 1,
                    [&second](ecs::AssetStore<Text>& texts) { second = texts.load("a"); });

    scene.runPhase(ecs::SystemPhase::Update);

    EXPECT_EQ(first, second);
    EXPECT_EQ(textLoads, 1);
}

}  // namespace

namespace {

TEST_F(EcsAssetTest, ForEachChangesAssetsSeenThroughHandles) {
    auto [texts]      = scene.fetch<ecs::AssetStore<Text>>();
    const auto handle = texts.load("a");

    texts.forEach([](Text& text) { text.content += "!"; });

    EXPECT_EQ(handle->content, "a!");
}

}  // namespace
