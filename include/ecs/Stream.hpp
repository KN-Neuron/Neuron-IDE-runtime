#ifndef STREAM_H
#define STREAM_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <utility>

#include "Scene.hpp"
#include "ViewParam.hpp"

namespace ecs {

// Stream<T>: a resource that calls its listeners as soon as a value is fired.
template <typename T>
class Stream {
   public:
    using Listener = std::function<void(const T&)>;

    Stream() = default;

    // Not copyable, so that taking a Stream<T> by value in a system does not compile.
    Stream(const Stream&)                = delete;
    Stream& operator=(const Stream&)     = delete;
    Stream(Stream&&) noexcept            = default;
    Stream& operator=(Stream&&) noexcept = default;
    ~Stream()                            = default;

    using ListenerId = std::uint64_t;

    ListenerId listen(Listener listener) {
        const ListenerId id = nextId++;
        listeners.push_back({id, std::move(listener), true});
        return id;
    }

    // Safe to call from a listener, also for itself. Returns false if `id` is not listening.
    bool unlisten(ListenerId id) {
        for (Entry& entry : listeners) {
            if (entry.id == id && entry.active) {
                entry.active = false;
                removeInactive();
                return true;
            }
        }
        return false;
    }

    // Calls the listeners in the order they were added. One added while firing is first
    // called by the next fire(); one removed while firing is not called any more.
    void fire(const T& value) {
        // Restores the depth also when a listener throws.
        struct Firing {
            Stream& stream;
            explicit Firing(Stream& stream) : stream(stream) { ++stream.depth; }
            Firing(const Firing&)            = delete;
            Firing& operator=(const Firing&) = delete;
            Firing(Firing&&)                 = delete;
            Firing& operator=(Firing&&)      = delete;
            ~Firing() {
                --stream.depth;
                stream.removeInactive();
            }
        };

        const Firing      firing(*this);
        const std::size_t count = listeners.size();
        for (std::size_t i = 0; i < count; ++i) {
            if (listeners[i].active) {
                listeners[i].listener(value);
            }
        }
    }

   private:
    struct Entry {
        ListenerId id;
        Listener   listener;
        bool       active;
    };

    // Waits for fire() to finish, so a running listener is never destroyed or moved.
    void removeInactive() {
        if (depth == 0) {
            std::erase_if(listeners, [](const Entry& entry) { return !entry.active; });
        }
    }

    // A deque, so a listener that adds another is not moved while it runs.
    std::deque<Entry> listeners;
    ListenerId        nextId = 0;
    int               depth  = 0;
};

// The stream is created on first use, so it needs no registration.
template <typename T>
struct ViewParam<Stream<T>> {
    static Stream<T>& fetch(Scene& scene) {
        if (!scene.resources().contains<Stream<T>>()) {
            scene.resources().insert(Stream<T>{});
        }
        return scene.resources().get<Stream<T>>();
    }
};

}  // namespace ecs

#endif  // STREAM_H
