#ifndef EXPERIMENT_NAME_HPP
#define EXPERIMENT_NAME_HPP

#include <string>

#include "ecs/Scene.hpp"

namespace experiment {

// What the experiment file calls the entity. Need not be unique.
struct Name : ecs::Component {
    std::string value;
};

}  // namespace experiment

#endif  // EXPERIMENT_NAME_HPP
