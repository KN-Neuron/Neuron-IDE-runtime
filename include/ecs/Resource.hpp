
#ifndef RESOURCE_H
#define RESOURCE_H

#include "ResourceStorage.hpp"
#include "Scene.hpp"
#include "ViewParam.hpp"

namespace ecs {

template <TypeKeyedResource T>
class Resource {
   public:
    explicit Resource(T& value) : value(&value) {}

    T* operator->() const { return value; }
    T& operator*() const { return *value; }

   private:
    T* value;
};

template <TypeKeyedResource T>
struct ViewParam<Resource<T>> {
    static Resource<T> fetch(Scene& scene) { return Resource<T>(scene.resources().get<T>()); }
};

}  // namespace ecs

#endif  // RESOURCE_H
