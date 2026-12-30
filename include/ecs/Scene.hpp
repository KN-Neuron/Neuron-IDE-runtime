
#ifndef SCENE_H
#define SCENE_H

#include <concepts>
#include <stdexcept>
#include <tuple>
#include <typeindex>
#include <unordered_set>
#include <utility>

#include "Common.hpp"
#include "ComponentStorage.hpp"
#include "EventQueue.hpp"
#include "ResourceStorage.hpp"
#include "SlotMap.hpp"
#include "SystemScheduler.hpp"
#include "ViewParam.hpp"

namespace ecs {

class Scene {
   public:
    Scene();

    Scene(const Scene&)            = delete;
    Scene& operator=(const Scene&) = delete;

    Entity createEntity();

    // Creates an entity that already has the given components.
    template <ComponentType First, ComponentType... Rest>
    Entity createEntity(First first, Rest... rest) {
        const Entity entity = createEntity();
        addComponent(entity, std::move(first));
        (addComponent(entity, std::move(rest)), ...);
        return entity;
    }

    // Adds a component, replacing existing components of its type. The components it
    // Requires are added first.
    template <ComponentType T>
    T& addComponent(Entity entity, T component = {}) {
        if (!entityMap.is_valid(entity)) {
            throw std::invalid_argument("component added to an unknown entity");
        }
        return attach(entity, std::move(component));
    }

    template <typename First, typename... Rest>
    void registerEvents() {
        registerEvent<First>();
        (registerEvent<Rest>(), ...);
    }

    // Same as DI, useful for registering listeners or firing events once, when initializing.
    template <typename... Params>
    auto fetch() {
        static_assert((Injectable<Params> && ...), "every parameter needs a ViewParam<T>");
        using Result = std::tuple<decltype(ViewParam<Params>::fetch(*this))...>;
        return Result{ViewParam<Params>::fetch(*this)...};
    }

    template <typename F>
    void addSystem(SystemPhase phase, int priority, F fn) {
        scheduler.add(phase, priority, makeSystem(std::move(fn)));
    }

    ComponentStorage& components();
    ResourceStorage&  resources();

    void runPhase(SystemPhase phase);

   private:
    // `Dependents` are the components whose requirements led to this one. They are about to
    // be added, so a requirement cycle stops there.
    template <typename... Dependents, typename T>
    T& attach(Entity entity, T component) {
        addRequirements<Dependents..., T>(entity, typename T::Requires{});
        const ComponentKey key = componentKey(component);
        // Marked before the call, so initialize() may itself add such a component.
        if (initializedKeys.insert(key).second) {
            component.initialize(*this);
        }
        return componentStorage.insert(key, entity, std::move(component));
    }

    template <typename... Dependents, typename... Required>
    void addRequirements([[maybe_unused]] Entity entity, Requirements<Required...> /*list*/) {
        (addRequirement<Required, Dependents...>(entity), ...);
    }

    template <typename Required, typename... Dependents>
    void addRequirement(Entity entity) {
        static_assert(ComponentType<Required>, "only components can be required");
        static_assert(std::default_initializable<Required>,
                      "a required component needs a constructor with no parameters");
        if constexpr (!(std::same_as<Required, Dependents> || ...)) {
            Required required{};
            if (!componentStorage.getByKey<Required>(entity, componentKey(required))) {
                attach<Dependents...>(entity, std::move(required));
            }
        }
    }

    template <typename T>
    void registerEvent() {
        if (!registeredEvents.insert(typeid(T)).second) {
            return;
        }
        if (!resourceStorage.contains<EventQueue<T>>()) {
            resourceStorage.insert(EventQueue<T>{});
        }
        scheduler.addFirst(SystemPhase::PreUpdate,
                           [](Scene& scene) { scene.resources().get<EventQueue<T>>().swap(); });
    }

    // Wraps `fn` so that its parameters are injected when it runs.
    template <typename F>
    static System makeSystem(F fn) {
        using Params = typename FunctionTraits<F>::Params;
        return makeSystem(std::move(fn), static_cast<Params*>(nullptr));
    }

    template <typename F, typename... Params>
    static System makeSystem(F fn, std::tuple<Params...>*) {
        static_assert((Injectable<Params> && ...), "every system parameter needs a SystemParam<T>");
        return [fn = std::move(fn)]([[maybe_unused]] Scene& scene) mutable {
            fn(ViewParam<Params>::fetch(scene)...);
        };
    }

    SlotMap<Entity, void> entityMap;
    ComponentStorage      componentStorage;
    ResourceStorage       resourceStorage;
    SystemScheduler       scheduler;

    std::unordered_set<ComponentKey, ComponentKeyHash> initializedKeys;
    std::unordered_set<std::type_index>                registeredEvents;
};

}  // namespace ecs

#endif  // SCENE_H
