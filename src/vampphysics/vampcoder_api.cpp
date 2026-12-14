#include "vampphysics/vampcoder_api.h"
#include "vampphysics/core.h"
#include <sstream>

namespace vampphysics::api {

EngineAPI::EngineAPI(Simulation& sim, loom::Loom& loom, Renderer& renderer)
    : m_sim(sim), m_loom(loom), m_renderer(renderer) {}

WorldInfo EngineAPI::world_info() const {
    return {m_sim.grid().width(), m_sim.grid().height(), m_sim.tick(), m_sim.time()};
}

void EngineAPI::resize_world(i32 width, i32 height) {
    (void)width; (void)height;
}

void EngineAPI::set_pixel(i32 x, i32 y, MaterialId mat, f32 temperature) {
    m_sim.set_pixel(x, y, mat, temperature);
}

MaterialId EngineAPI::get_pixel_material(i32 x, i32 y) const {
    return m_sim.pixel_material(x, y);
}

PixelResult EngineAPI::get_pixel(i32 x, i32 y) const {
    PixelResult r{};
    const Cell& c = m_sim.grid().cell(x, y);
    // Noita has no per-pixel temperature; report a nominal value (burning pixels read hot)
    const f32 temp = (c.flags & FLAG_ON_FIRE) ? 600.0f : 20.0f;
    r.material = c.material;
    r.temperature = temp;
    if (c.material == MATERIAL_NONE) {
        r = PixelResult{MATERIAL_NONE, temp, 30, 40, 60, 255};
    } else {
        auto col = m_sim.materials()[c.material].color;
        r = PixelResult{c.material, temp, col.r, col.g, col.b, col.a};
    }
    return r;
}

void EngineAPI::step(f32 dt) {
    if (!m_paused) m_sim.step(dt);
}

void EngineAPI::set_paused(bool paused) { m_paused = paused; }
bool EngineAPI::is_paused() const { return m_paused; }

std::vector<std::string> EngineAPI::list_capsules() const {
    std::vector<std::string> out;
    for (const auto& c : m_loom.registry().list()) {
        out.push_back(c.id + " (" + c.version + ") " + (c.approved ? "[approved]" : "[pending]"));
    }
    return out;
}

bool EngineAPI::capsule_get(const std::string& id, std::string& out_json) const {
    loom::Capsule c{};
    if (!m_loom.registry().get(id, c)) return false;
    std::ostringstream os;
    os << "{" << "\"id\":\"" << c.id << "\",\"version\":\"" << c.version
       << "\",\"meaning\":\"" << c.meaning << "\",\"approved\":" << (c.approved ? "true" : "false")
       << "}";
    out_json = os.str();
    return true;
}

void EngineAPI::capsule_register(const std::string& json) {
    loom::Capsule c{};
    c.id = "capsule_" + std::to_string(m_loom.registry().list().size());
    c.version = "1.0.0";
    c.meaning = json.size() > 0 ? json.substr(0, 64) : "imported";
    m_loom.register_capsule(c);
}

void EngineAPI::capsule_approve(const std::string& id) {
    m_loom.registry().approve(id);
}

std::string EngineAPI::compose_goal(const std::string& goal) {
    auto opt = m_loom.compose(goal, {});
    if (!opt) return "{}";
    auto& c = *opt;
    m_loom.register_capsule(c);
    std::ostringstream os;
    os << "{" << "\"id\":\"" << c.id << "\",\"meaning\":\"" << c.meaning << "\"}";
    return os.str();
}

std::string EngineAPI::assemble_goal(const std::string& goal) {
    auto opt = m_loom.assemble(goal);
    if (!opt) return "{}";
    auto& c = *opt;
    std::ostringstream os;
    os << "{" << "\"id\":\"" << c.id << "\",\"meaning\":\"" << c.meaning << "\"}";
    return os.str();
}

void EngineAPI::run_capsule(const std::string& id, u32 ticks) {
    loom::Capsule c{};
    if (m_loom.registry().get(id, c)) {
        m_loom.run_capsule(c, ticks);
    }
}

loom::TestResult EngineAPI::validate_capsule(const std::string& id) {
    loom::Capsule c{};
    if (!m_loom.registry().get(id, c)) return {};
    return m_loom.validate(c);
}

void EngineAPI::inject_event(Event e) {
    m_loom.on_sim_event(e);
}

std::vector<u8> EngineAPI::render_frame() {
    return m_renderer.render(m_sim.grid(), m_sim.materials());
}

} // namespace vampphysics::api
