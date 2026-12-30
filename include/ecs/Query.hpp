
#ifndef QUERY_H
#define QUERY_H

#include <cstddef>
#include <tuple>
#include <utility>
#include <vector>

#include "Common.hpp"
#include "Component.hpp"
#include "Scene.hpp"
#include "ViewParam.hpp"

namespace ecs {

// Important: Never insert/remove components of type included in Ts while iterating over query.
template <TypeKeyedComponent... Ts>
class Query {
   public:
    using Matches = std::vector<std::tuple<Entity, Ts*...>>;

    explicit Query(Matches matches) : matches(std::move(matches)) {}

    auto begin() const { return matches.begin(); }
    auto end() const { return matches.end(); }

    std::size_t size() const { return matches.size(); }

   private:
    Matches matches;
};

template <TypeKeyedComponent... Ts>
struct ViewParam<Query<Ts...>> {
    static Query<Ts...> fetch(Scene& scene) {
        return Query<Ts...>(scene.components().query<Ts...>());
    }
};

}  // namespace ecs

#endif  // QUERY_H
