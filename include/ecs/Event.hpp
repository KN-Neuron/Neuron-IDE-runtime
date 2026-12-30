#ifndef EVENT_H
#define EVENT_H

#include <utility>

#include "EventQueue.hpp"
#include "Scene.hpp"
#include "ViewParam.hpp"

namespace ecs {

// Allows reading an event queue
template <typename T>
class EventReader {
   public:
    explicit EventReader(const EventQueue<T>& queue) : queue(&queue) {}

    auto begin() const { return queue->readable().begin(); }
    auto end() const { return queue->readable().end(); }

    std::size_t size() const { return queue->readable().size(); }

   private:
    const EventQueue<T>* queue;
};

// Allows writing to an event stream
template <typename T>
class EventWriter {
   public:
    explicit EventWriter(EventQueue<T>& queue) : queue(&queue) {}

    void send(T event) const { queue->send(std::move(event)); }

   private:
    EventQueue<T>* queue;
};

template <typename T>
struct ViewParam<EventReader<T>> {
    static EventReader<T> fetch(Scene& scene) {
        scene.registerEvents<T>();
        return EventReader<T>(scene.resources().get<EventQueue<T>>());
    }
};

template <typename T>
struct ViewParam<EventWriter<T>> {
    static EventWriter<T> fetch(Scene& scene) {
        scene.registerEvents<T>();
        return EventWriter<T>(scene.resources().get<EventQueue<T>>());
    }
};

}  // namespace ecs

#endif  // EVENT_H
