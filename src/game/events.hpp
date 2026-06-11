#pragma once

#include <glm/glm.hpp>

#include <vector>

namespace lews {

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------
// A tiny per-frame event queue. Systems push gameplay events; the Engine drains
// them after the schedule runs. This decouples "something happened" from "react
// to it" — sound, particles, scripting hooks (Phase 3, Item 14) subscribe here
// instead of being wired into the systems that cause the events.

enum class EventType {
    BlockBroken,
    BlockPlaced,
    PlayerDied,
    PlayerRespawned,
};

struct Event {
    EventType type;
    glm::ivec3 pos{0};  // block position for Block* events; unused otherwise
};

class EventQueue {
public:
    void push(const Event& e) { events_.push_back(e); }
    const std::vector<Event>& events() const { return events_; }
    void clear() { events_.clear(); }

private:
    std::vector<Event> events_;
};

}  // namespace lews
