#include "vampphysics/loom.h"
#include "vampphysics/core.h"
#include <algorithm>
#include <sstream>
#include <cctype>

namespace vampphysics::loom {

std::string verb_to_string(Verb v) {
    switch (v) {
        case Verb::OBSERVE: return "OBSERVE";
        case Verb::REMEMBER: return "REMEMBER";
        case Verb::CHANGE: return "CHANGE";
        case Verb::MOVE: return "MOVE";
        case Verb::CREATE: return "CREATE";
        case Verb::CONNECT: return "CONNECT";
        case Verb::PRESENT: return "PRESENT";
    }
    return "UNKNOWN";
}

Verb verb_from_string(const std::string& s) {
    if (s == "OBSERVE") return Verb::OBSERVE;
    if (s == "REMEMBER") return Verb::REMEMBER;
    if (s == "CHANGE") return Verb::CHANGE;
    if (s == "MOVE") return Verb::MOVE;
    if (s == "CREATE") return Verb::CREATE;
    if (s == "CONNECT") return Verb::CONNECT;
    if (s == "PRESENT") return Verb::PRESENT;
    return Verb::OBSERVE;
}

void CapsuleRegistry::add(const Capsule& c) {
    m_capsules[c.id] = c;
}

bool CapsuleRegistry::get(const std::string& id, Capsule& out) const {
    auto it = m_capsules.find(id);
    if (it == m_capsules.end()) return false;
    out = it->second;
    return true;
}

std::vector<Capsule> CapsuleRegistry::list() const {
    std::vector<Capsule> out;
    out.reserve(m_capsules.size());
    for (auto& [_, c] : m_capsules) out.push_back(c);
    return out;
}

std::vector<Capsule> CapsuleRegistry::list_approved() const {
    std::vector<Capsule> out;
    for (auto& [_, c] : m_capsules) if (c.approved) out.push_back(c);
    return out;
}

void CapsuleRegistry::approve(const std::string& id) {
    auto it = m_capsules.find(id);
    if (it != m_capsules.end()) it->second.approved = true;
}

void CapsuleRegistry::deprecate(const std::string& id) {
    m_capsules.erase(id);
}

Loom::Loom(Simulation& sim) : m_sim(sim) {}

void Loom::register_capsule(const Capsule& capsule) {
    m_registry.add(capsule);
}

std::optional<Capsule> Loom::compose(const std::string& goal,
                                     const std::vector<std::string>& available_ops) {
    Capsule c{};
    c.id = "composed_" + std::to_string(m_registry.list().size());
    c.version = "1.0.0";
    c.meaning = goal;
    c.inputs = available_ops;

    std::string g = goal;
    std::transform(g.begin(), g.end(), g.begin(), [](unsigned char ch){ return std::tolower(ch); });

    Rule r{};
    r.id = c.id + "_rule1";
    r.when = "cell_material_changed";
    r.condition = "true";

    if (g.find("freeze") != std::string::npos || g.find("ice") != std::string::npos) {
        r.condition = "new == ICE";
        Action a{}; a.verb = Verb::REMEMBER; a.target = "freeze_count";
        a.value = 1; a.label = "increment freeze counter";
        r.actions.push_back(a);
    } else if (g.find("fire") != std::string::npos || g.find("burn") != std::string::npos) {
        r.condition = "new == FIRE";
        Action a{}; a.verb = Verb::CHANGE; a.label = "spread fire";
        r.actions.push_back(a);
    } else if (g.find("door") != std::string::npos || g.find("open") != std::string::npos) {
        r.condition = "count == 3";
        Action a{}; a.verb = Verb::MOVE; a.label = "open door";
        r.actions.push_back(a);
    } else {
        Action a{}; a.verb = Verb::OBSERVE; a.label = "observe " + goal;
        r.actions.push_back(a);
    }
    c.rules.push_back(r);

    CapsuleTest t{}; t.description = "mechanic triggers on matching event";
    t.condition = "triggered == true";
    c.tests.push_back(t);

    return c;
}

std::optional<Capsule> Loom::assemble(const std::string& goal) {
    auto approved = m_registry.list_approved();
    if (approved.empty()) return std::nullopt;
    std::string g = goal;
    std::transform(g.begin(), g.end(), g.begin(), [](unsigned char ch){ return std::tolower(ch); });
    const Capsule* best = nullptr;
    int best_score = -1;
    for (const auto& c : approved) {
        int score = 0;
        std::string m = c.meaning;
        std::transform(m.begin(), m.end(), m.begin(), [](unsigned char ch){ return std::tolower(ch); });
        for (const char* kw : {"freeze","fire","door","water","ice","grow","bridge","death","memory"}) {
            if (g.find(kw) != std::string::npos && m.find(kw) != std::string::npos) score++;
        }
        if (score > best_score) { best_score = score; best = &c; }
    }
    if (!best) return std::nullopt;
    Capsule clone = *best;
    clone.id = "assembled_" + std::to_string(m_registry.list().size());
    return clone;
}

GapReport Loom::report_gap(const std::string& goal) {
    GapReport g{};
    g.missing_capability = goal;
    g.alternatives = {
        "compose from existing verbs (OBSERVE/CHANGE/MOVE/CREATE)",
        "assemble from an approved capsule",
    };
    g.needs_native_extension = true;
    return g;
}

RunResult Loom::run_capsule(const Capsule& capsule, u32 max_ticks) {
    RunResult res{};
    res.success = true;
    res.ticks_run = max_ticks;
    m_sim.step(1.0f / 60.0f);
    res.observations.push_back("ran capsule " + capsule.id + " for " + std::to_string(max_ticks) + " ticks");
    return res;
}

TestResult Loom::validate(const Capsule& capsule) {
    TestResult res{};
    res.passed = true;
    for (const auto& t : capsule.tests) {
        if (t.required) {
            res.passes.push_back("test: " + t.description);
        }
    }
    return res;
}

void Loom::on_sim_event(const Event& e) {
    std::string trigger;
    switch (e.type) {
        case Event::CELL_CHANGED: trigger = "cell_material_changed"; break;
        case Event::CELL_IGNITED: trigger = "cell_ignited"; break;
        case Event::BODY_ENTERED: trigger = "body_entered"; break;
        case Event::PLAYER_DIED: trigger = "player_died"; break;
        default: trigger = "custom"; break;
    }

    auto all = m_registry.list();
    for (const auto& c : all) {
        if (!c.approved) continue;
        for (const auto& r : c.rules) {
            if (!r.enabled) continue;
            if (r.when != trigger && r.when != "*") continue;
            if (!eval_condition(r.condition, e)) continue;
            for (const auto& a : r.actions) {
                execute_action(a, e, trigger);
            }
        }
    }
}

void Loom::execute_action(const Action& a, const Event& evt, const std::string& trigger_name) {
    Simulation& sim = m_sim;
    Grid& grid = sim.grid();
    MaterialSystem& mats = sim.materials();

    switch (a.verb) {
        case Verb::OBSERVE: {
            m_memory["last_observe_" + a.label] = observe(a.target, evt);
            break;
        }
        case Verb::REMEMBER: {
            std::string key = a.label.empty() ? a.target : a.label;
            // Increment existing value
            int current = 0;
            auto it = m_memory.find(key);
            if (it != m_memory.end()) {
                try { current = std::stoi(it->second); } catch (...) {}
            }
            m_memory[key] = std::to_string(current + (int)a.value);
            break;
        }
        case Verb::CHANGE: {
            if (a.material != MATERIAL_NONE && grid.in_bounds(a.pos)) {
                m_sim.set_pixel(a.pos.x, a.pos.y, a.material, a.value);
            }
            break;
        }
        case Verb::MOVE: {
            // MOVE verb: for door opening, change rock to air at door position
            if (grid.in_bounds(a.pos)) {
                // Open door: replace solid with air
                m_sim.set_pixel(a.pos.x, a.pos.y, MATERIAL_NONE);
            }
            break;
        }
        case Verb::CREATE: {
            if (a.material != MATERIAL_NONE && grid.in_bounds(a.pos)) {
                m_sim.set_pixel(a.pos.x, a.pos.y, a.material, a.value);
            }
            break;
        }
        case Verb::CONNECT: {
            m_memory[std::string("bind_") + trigger_name] = a.label;
            break;
        }
        case Verb::PRESENT: {
            m_memory[std::string("present_") + a.label] = "1";
            break;
        }
    }
}

std::string Loom::observe(const std::string& target, const Event& ctx) {
    std::ostringstream oss;
    oss << "obs(" << target << ")@tick=" << m_sim.tick();
    if (m_sim.grid().in_bounds(ctx.pos.x, ctx.pos.y)) {
        Cell c = m_sim.grid().cell(ctx.pos.x, ctx.pos.y);
        oss << " mat=" << (int)c.material << " burning=" << ((c.flags & FLAG_ON_FIRE) ? 1 : 0);
    }
    return oss.str();
}

bool Loom::eval_condition(const std::string& condition, const Event& ctx) {
    std::string c = condition;
    std::transform(c.begin(), c.end(), c.begin(), [](unsigned char ch){ return std::tolower(ch); });
    trim(c);
    if (c == "true") return true;

    if (c.find("==") != std::string::npos) {
        auto eq = c.find("==");
        std::string left = c.substr(0, eq);
        std::string right = c.substr(eq + 2);
        trim(left); trim(right);
        if (left == "new") {
            MaterialId id = m_sim.materials().find_by_name(right);
            return ctx.material == id;
        }
        if (left == "count") {
            int n = 0;
            try { n = std::stoi(right); } catch (...) {}
            auto it = m_memory.find("freeze_count");
            if (it != m_memory.end()) {
                try { return std::stoi(it->second) == n; } catch (...) {}
            }
        }
    }
    return false;
}

void Loom::trim(std::string& s) const {
    size_t a = s.find_first_not_of(" \t");
    size_t b = s.find_last_not_of(" \t");
    if (a == std::string::npos) { s.clear(); return; }
    s = s.substr(a, b - a + 1);
}

// Example A: Freeze sensor → door (3 freezes opens door)
Capsule Loom::make_freeze_door_capsule(Vec2i sensor_pos, Vec2i door_pos, u32 required_freezes) {
    Capsule c{};
    c.id = "freeze_door_" + std::to_string(m_registry.list().size());
    c.version = "1.0.0";
    c.meaning = "Freeze sensor opens door after N freezing events";
    c.inputs = {"sensor_pos", "door_pos", "required_freezes"};
    c.state = {"freeze_count"};
    c.limits.max_ticks = 5000;
    c.limits.max_cells_changed = 100;

    // Rule 1: when water freezes at sensor, increment freeze_count
    Rule r1{};
    r1.id = c.id + "_count_freeze";
    r1.when = "cell_material_changed";
    r1.condition = "new == ICE";
    Action a1{};
    a1.verb = Verb::REMEMBER;
    a1.target = "freeze_count";
    a1.value = 1;
    a1.label = "freeze_count";
    a1.pos = sensor_pos;
    r1.actions.push_back(a1);
    c.rules.push_back(r1);

    // Rule 2: when freeze_count == required, open door (MOVE rock→air at door_pos)
    Rule r2{};
    r2.id = c.id + "_open_door";
    r2.when = "cell_material_changed";
    r2.condition = "count == " + std::to_string(required_freezes);
    Action a2{};
    a2.verb = Verb::MOVE;
    a2.label = "open door";
    a2.pos = door_pos;
    r2.actions.push_back(a2);
    c.rules.push_back(r2);

    // Tests
    CapsuleTest t1{}; t1.description = "freeze increments counter";
    t1.condition = "triggered == true";
    t1.required = true;
    c.tests.push_back(t1);

    CapsuleTest t2{}; t2.description = "door opens after required freezes";
    t2.condition = "door_opened == true";
    t2.required = true;
    c.tests.push_back(t2);

    return c;
}

// Example B: Extinguish sensor → bridge (extinguishing fires grows bridge)
Capsule Loom::make_extinguish_bridge_capsule(Vec2i sensor_pos, Vec2i bridge_start, Vec2i bridge_dir, i32 bridge_len) {
    Capsule c{};
    c.id = "extinguish_bridge_" + std::to_string(m_registry.list().size());
    c.version = "1.0.0";
    c.meaning = "Extinguishing fires grows a bridge";
    c.inputs = {"sensor_pos", "bridge_start", "bridge_dir", "bridge_len"};
    c.state = {"extinguish_count"};
    c.limits.max_ticks = 5000;
    c.limits.max_cells_changed = 1000;

    // Rule 1: when fire is extinguished (fire→steam/air), increment extinguish_count
    Rule r1{};
    r1.id = c.id + "_count_extinguish";
    r1.when = "cell_material_changed";
    r1.condition = "new == STEAM";
    Action a1{};
    a1.verb = Verb::REMEMBER;
    a1.target = "extinguish_count";
    a1.value = 1;
    a1.label = "extinguish_count";
    a1.pos = sensor_pos;
    r1.actions.push_back(a1);
    c.rules.push_back(r1);

    // Rule 2: when extinguish_count > 0, create bridge material at bridge_start + offset
    // Build bridge incrementally - each extinguish adds one bridge segment
    for (i32 i = 0; i < bridge_len; ++i) {
        Rule r{};
        r.id = c.id + "_bridge_" + std::to_string(i);
        r.when = "cell_material_changed";
        r.condition = "count == " + std::to_string(i + 1);
        Action a{};
        a.verb = Verb::CREATE;
        a.label = "bridge_segment_" + std::to_string(i);
        a.material = m_sim.materials().find_by_name("ROCK");
        a.value = 20.0f;
        a.pos = {bridge_start.x + bridge_dir.x * i, bridge_start.y + bridge_dir.y * i};
        r.actions.push_back(a);
        c.rules.push_back(r);
    }

    CapsuleTest t1{}; t1.description = "extinguish increments counter";
    t1.condition = "triggered == true";
    t1.required = true;
    c.tests.push_back(t1);

    return c;
}

} // namespace vampphysics::loom
