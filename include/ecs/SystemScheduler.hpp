
#ifndef SYSTEMSCHEDULER_H
#define SYSTEMSCHEDULER_H

#include <cstdint>
#include <functional>
#include <map>

namespace ecs {

class Scene;

using System = std::function<void(Scene&)>;

enum class SystemPhase { PreUpdate, Update, PostUpdate, Render };

// Keeps systems ordered by phase and priority.
class SystemScheduler {
   public:
    // Lower priority runs first; equal priorities run in registration order.
    void add(SystemPhase phase, int priority, System system);

    // Runs before every system added with add(), whatever its priority.
    void addFirst(SystemPhase phase, System system);

    void run(SystemPhase phase, Scene& scene);

   private:
    // multimap: a system may register new systems while its phase is running.
    std::map<SystemPhase, std::multimap<std::int64_t, System>> systems;
};

}  // namespace ecs

#endif  // SYSTEMSCHEDULER_H
