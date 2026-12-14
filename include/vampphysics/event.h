#pragma once

#include "vampphysics/core.h"
#include "vampphysics/simulation.h"

namespace vampphysics {

class EventBus {
public:
    using Listener = std::function<void(const Event&)>;
    void subscribe(Event::Type type, Listener listener);
    void publish(const Event& event);

private:
    std::vector<std::pair<Event::Type, Listener>> m_listeners;
};

} // namespace vampphysics
