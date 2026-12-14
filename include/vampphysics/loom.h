#pragma once

#include "vampphysics/core.h"
#include "vampphysics/simulation.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <functional>
#include <optional>
#include <cstdint>

namespace vampphysics::loom {

enum class Verb : u8 {
    OBSERVE,
    REMEMBER,
    CHANGE,
    MOVE,
    CREATE,
    CONNECT,
    PRESENT,
};

std::string verb_to_string(Verb v);
Verb verb_from_string(const std::string& s);

struct Action {
    Verb verb = Verb::CHANGE;
    std::string target;
    MaterialId material = MATERIAL_NONE;
    f32 value = 0.0f;
    Vec2i pos{0, 0};
    EntityId entity = ENTITY_NONE;
    std::string label;
};

struct Rule {
    std::string id;
    std::string when;
    std::string condition;
    std::vector<Action> actions;
    bool enabled = true;
    u32 times_triggered = 0;
    u32 max_triggers = 0;
};

struct CapsuleTest {
    std::string description;
    std::string condition;
    bool required = true;
};

struct CapsuleLimits {
    u32 max_ticks = 1000;
    u32 max_entities = 100;
    u32 max_cells_changed = 1000;
    f32 max_heat = 1000.0f;
};

struct Capsule {
    std::string id;
    std::string version;
    std::string meaning;
    std::vector<std::string> inputs;
    std::vector<std::string> state;
    std::vector<Rule> rules;
    std::string presentation;
    CapsuleLimits limits;
    std::vector<CapsuleTest> tests;
    bool approved = false;
    TickId created_at = 0;
};

class CapsuleRegistry {
public:
    void add(const Capsule& c);
    bool get(const std::string& id, Capsule& out) const;
    std::vector<Capsule> list() const;
    std::vector<Capsule> list_approved() const;
    void approve(const std::string& id);
    void deprecate(const std::string& id);

private:
    std::unordered_map<std::string, Capsule> m_capsules;
};

struct GapReport {
    std::string missing_capability;
    std::vector<std::string> alternatives;
    bool needs_native_extension = false;
};

struct RunResult {
    bool success = false;
    u32 ticks_run = 0;
    std::vector<Event> events;
    std::vector<std::string> observations;
};

struct TestResult {
    bool passed = false;
    std::vector<std::string> failures;
    std::vector<std::string> passes;
};

class Loom {
public:
    Loom(Simulation& sim);

    void register_capsule(const Capsule& capsule);

    // Compose: keyword-based capsule creation (honest about limitations)
    std::optional<Capsule> compose(const std::string& goal,
                                   const std::vector<std::string>& available_ops);

    // Assemble: return a clone of a matching approved capsule
    std::optional<Capsule> assemble(const std::string& goal);

    // Extend: report missing capability
    GapReport report_gap(const std::string& goal);

    // Run capsule for N ticks
    RunResult run_capsule(const Capsule& capsule, u32 max_ticks);

    // Validate capsule tests
    TestResult validate(const Capsule& capsule);

    // Event dispatch from simulation
    void on_sim_event(const Event& e);

    // Two public composition examples:
    // Example A: freeze sensor → door (3 freezes opens door)
    Capsule make_freeze_door_capsule(Vec2i sensor_pos, Vec2i door_pos, u32 required_freezes = 3);
    // Example B: extinguish sensor → bridge (extinguish fires grows bridge)
    Capsule make_extinguish_bridge_capsule(Vec2i sensor_pos, Vec2i bridge_start, Vec2i bridge_dir, i32 bridge_len);

    CapsuleRegistry& registry() { return m_registry; }

    // Get current memory for debugging
    const std::unordered_map<std::string, std::string>& memory() const { return m_memory; }

private:
    Simulation& m_sim;
    CapsuleRegistry m_registry;
    std::unordered_map<std::string, std::string> m_memory;

    void execute_action(const Action& a, const Event& evt, const std::string& trigger_name);
    std::string observe(const std::string& target, const Event& ctx);
    bool eval_condition(const std::string& condition, const Event& ctx);
    void trim(std::string& s) const;
};

} // namespace vampphysics::loom
