// Assets are data loaded once per key and shared, such as images or fonts.
#ifndef ASSETS_H
#define ASSETS_H

#include <concepts>
#include <map>
#include <memory>
#include <utility>

#include "Scene.hpp"
#include "ViewParam.hpp"

namespace ecs {

// Specialize for each asset type T:
//
//   using Key = ...;                      // ordered with <, names one asset
//   static T load(const Key& key);        // throws if the asset cannot be loaded
//   static Key resolve(const Key& key);   // optional, maps equal assets to one key
template <typename T>
struct AssetLoader;

template <typename T>
concept LoadableAsset = requires(const typename AssetLoader<T>::Key& key) {
    { AssetLoader<T>::load(key) } -> std::same_as<T>;
};

// Shared, read-only access to a loaded asset, for components to keep. It keeps the asset
// alive, also after the scene is gone.
template <typename T>
using Handle = std::shared_ptr<const T>;

// Keeps every asset of type T loaded for as long as the scene. Systems take it by reference.
template <LoadableAsset T>
class AssetStore {
   public:
    using Key = typename AssetLoader<T>::Key;

    AssetStore() = default;

    // Not copyable, so that taking an AssetStore<T> by value in a system does not compile.
    AssetStore(const AssetStore&)                = delete;
    AssetStore& operator=(const AssetStore&)     = delete;
    AssetStore(AssetStore&&) noexcept            = default;
    AssetStore& operator=(AssetStore&&) noexcept = default;
    ~AssetStore()                                = default;

    // A failed load leaves nothing cached, so the next call tries again.
    Handle<T> load(const Key& key) {
        const Key resolved = resolve(key);
        auto      found    = assets.find(resolved);
        if (found == assets.end()) {
            auto asset = std::make_shared<T>(AssetLoader<T>::load(resolved));
            found      = assets.emplace(resolved, std::move(asset)).first;
        }
        return found->second;
    }

    // For work that changes loaded assets in place, such as uploading images to the GPU.
    template <typename F>
    void forEach(F function) {
        for (auto& [key, asset] : assets) {
            function(*asset);
        }
    }

   private:
    static Key resolve(const Key& key) {
        if constexpr (requires { AssetLoader<T>::resolve(key); }) {
            return AssetLoader<T>::resolve(key);
        } else {
            return key;
        }
    }

    std::map<Key, std::shared_ptr<T>> assets;
};

// The store is created on first use, so it needs no registration.
template <LoadableAsset T>
struct ViewParam<AssetStore<T>> {
    static AssetStore<T>& fetch(Scene& scene) {
        if (!scene.resources().contains<AssetStore<T>>()) {
            scene.resources().insert(AssetStore<T>{});
        }
        return scene.resources().get<AssetStore<T>>();
    }
};

}  // namespace ecs

#endif  // ASSETS_H
