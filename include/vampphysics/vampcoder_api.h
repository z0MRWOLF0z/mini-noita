#pragma once

#include "vampphysics/core.h"
#include "vampphysics/simulation.h"
#include "vampphysics/loom.h"
#include "vampphysics/renderer.h"
#include <string>
#include <vector>
#include <functional>

namespace vampphysics::api {

struct WorldInfo {
    i32 width, height;
    TickId tick;
    f32 time;
};

struct PixelResult {
    MaterialId material;
    f32 temperature;
    u8 r, g, b, a;
};

class EngineAPI {
public:
    EngineAPI(Simulation& sim, loom::Loom& loom, Renderer& renderer);

    WorldInfo world_info() const;
    void resize_world(i32 width, i32 height);
    void set_pixel(i32 x, i32 y, MaterialId mat, f32 temperature = 20.0f);
    MaterialId get_pixel_material(i32 x, i32 y) const;
    PixelResult get_pixel(i32 x, i32 y) const;

    void step(f32 dt);
    void set_paused(bool paused);
    bool is_paused() const;

    std::vector<std::string> list_capsules() const;
    bool capsule_get(const std::string& id, std::string& out_json) const;
    void capsule_register(const std::string& json);
    void capsule_approve(const std::string& id);

    std::string compose_goal(const std::string& goal);
    std::string assemble_goal(const std::string& goal);
    void run_capsule(const std::string& id, u32 ticks);
    loom::TestResult validate_capsule(const std::string& id);

    void inject_event(Event e);

    std::vector<u8> render_frame();

private:
    Simulation& m_sim;
    loom::Loom& m_loom;
    Renderer& m_renderer;
    bool m_paused = false;
};

} // namespace vampphysics::api
