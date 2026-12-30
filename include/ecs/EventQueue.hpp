#ifndef EVENTQUEUE_H
#define EVENTQUEUE_H

#include <utility>
#include <vector>

namespace ecs {

// Double-buffered queue: event becomes readable after the next swap()
// and stays readable until the one after it.
template <typename T>
class EventQueue {
   public:
    void send(T event) { pending.push_back(std::move(event)); }

    const std::vector<T>& readable() const { return current; }

    void swap() {
        current.clear();
        current.swap(pending);
    }

   private:
    std::vector<T> current;
    std::vector<T> pending;
};

}  // namespace ecs

#endif  // EVENTQUEUE_H
