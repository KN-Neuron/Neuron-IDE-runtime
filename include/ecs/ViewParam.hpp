
#ifndef VIEWPARAM_H
#define VIEWPARAM_H

namespace ecs {

class Scene;

// Specializations define how it is handled
template <typename T>
struct ViewParam;

template <typename T>
concept Injectable = requires(Scene& scene) { ViewParam<T>::fetch(scene); };

template <>
struct ViewParam<Scene> {
    static Scene& fetch(Scene& scene) { return scene; }
};

}  // namespace ecs

#endif  // VIEWPARAM_H
