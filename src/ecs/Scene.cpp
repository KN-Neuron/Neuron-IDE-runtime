
#include "ecs/Scene.hpp"

namespace ecs {

Scene::Scene() = default;

Entity Scene::createEntity() { return entityMap.create(); }

void Scene::runPhase(SystemPhase phase) { scheduler.run(phase, *this); }

ComponentStorage& Scene::components() { return componentStorage; }

ResourceStorage& Scene::resources() { return resourceStorage; }

}  // namespace ecs
