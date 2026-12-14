#include "vampphysics/event.h"

namespace vampphysics {

void EventBus::subscribe(Event::Type type, Listener listener) {
    m_listeners.emplace_back(type, std::move(listener));
}

void EventBus::publish(const Event& event) {
    for (auto& [t, l] : m_listeners) {
        if (t == event.type || t == Event::CUSTOM) {
            l(event);
        }
    }
}

} // namespace vampphysics
