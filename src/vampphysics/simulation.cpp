#include "vampphysics/simulation.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <cstdio>
#include <cstdlib>

namespace vampphysics {

namespace {

// Fresh cell of material `mat`, initialised the way Noita spawns pixels:
// gases get a lifetime, flames get a random life, permanently burning
// materials (lava) start on fire.
Cell build_cell(const MaterialSystem& ms, Rng& rng, MaterialId mat, u8 keep_variant = 0, bool keep = false) {
    Cell c;
    c.material = mat;
    c.variant = keep ? keep_variant : (u8)rng.below(256);
    if (mat == MATERIAL_NONE) return c;
    const MaterialProps& p = ms.get(mat);
    if (p.on_fire) c.flags |= FLAG_ON_FIRE;
    if (p.type == CellType::Fire) {
        c.hp = (u16)std::max(2, (i32)(p.flame_life * (0.5f + rng.unit())));
    } else if (p.lifetime > 0) {
        c.hp = (u16)std::max(2, (i32)(p.lifetime * (0.75f + 0.5f * rng.unit())));
    } else if (p.on_fire && p.fire_hp > 0) {
        c.hp = (u16)p.fire_hp;
    }
    return c;
}

const i32 DX8[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
const i32 DY8[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
const i32 DX4[4] = {0, 1, 0, -1};
const i32 DY4[4] = {1, 0, -1, 0};

} // namespace

// Per-chunk scratch data. Everything a chunk worker produces goes in here and
// is merged serially afterwards, so results never depend on thread timing.
struct Simulation::ChunkCtx {
    Rng rng;
    std::vector<Event> events;
    std::vector<ExplosionDesc> explosions;
    u32 updated = 0;
    i32 cx = 0, cy = 0;
};

// ===========================================================================
// ChunkUpdater - the cellular automaton rules for one 64x64 chunk.
// ===========================================================================
class ChunkUpdater {
public:
    ChunkUpdater(Simulation& s, Simulation::ChunkCtx& c, u8 stamp)
        : sim(s), g(s.m_grid), m(s.m_materials), ctx(c), r(c.rng), stamp(stamp) {}

    void update_cell(i32 x, i32 y);

private:
    Simulation& sim;
    Grid& g;
    const MaterialSystem& m;
    Simulation::ChunkCtx& ctx;
    Rng& r;
    u8 stamp;

    // ---- helpers ----------------------------------------------------------
    Cell* cellp(i32 x, i32 y) { return g.in_bounds(x, y) ? &g.at(x, y) : nullptr; }
    void wake(i32 x, i32 y) { g.wake(x, y, ctx.cx, ctx.cy); }
    const MaterialProps& P(const Cell& c) const { return m.get(c.material); }

    void event(Event::Type t, i32 x, i32 y, MaterialId mat, const char* label) {
        Event e; e.type = t; e.pos = {x, y}; e.material = mat; e.tick = sim.m_tick; e.label = label;
        ctx.events.push_back(std::move(e));
    }

    bool can_enter(const MaterialProps& mp, const Cell* t) const;
    void swap_cells(i32 x1, i32 y1, i32 x2, i32 y2);
    void put(i32 x, i32 y, MaterialId mat) {   // replace a pixel, keeping its colour variant
        Cell& old = g.at(x, y);
        Cell n = build_cell(m, r, mat, old.variant, true);
        n.stamp = stamp;
        old = n;
        wake(x, y);
    }

    bool burn(i32 x, i32 y);
    void burn_out(i32 x, i32 y);
    void ignite_cell(i32 x, i32 y);
    void try_ignite(i32 x, i32 y, f32 src_temp);
    bool open_neighbor(i32 x, i32 y) const;
    void emit_nearby(i32 x, i32 y, MaterialId mat);

    bool react(i32 x, i32 y);
    void apply_reaction(i32 ax, i32 ay, i32 bx, i32 by, MaterialId oa, MaterialId ob);

    // returns 0 = did not move, 1 = moved and may keep falling, 2 = moved then got blocked
    int fall(i32& x, i32& y, const MaterialProps& mp, i32& vy_out);
    void powder(i32 x, i32 y, const MaterialProps& mp);
    void liquid(i32 x, i32 y, const MaterialProps& mp);
    void flow(i32 x, i32 y, const MaterialProps& mp);
    void gas(i32 x, i32 y, const MaterialProps& mp);
    void flame(i32 x, i32 y, const MaterialProps& mp);
};

bool ChunkUpdater::can_enter(const MaterialProps& mp, const Cell* t) const {
    if (!t) return false;                          // world edge is solid
    if (t->material == MATERIAL_NONE) return true;
    if (t->flags & FLAG_BODY) return false;
    const MaterialProps& tp = m.get(t->material);
    switch (mp.type) {
    case CellType::Powder:
    case CellType::Liquid:
        if (tp.type == CellType::Gas || tp.type == CellType::Fire) return true;
        if (tp.type == CellType::Liquid) return !tp.liquid_static && mp.density > tp.density;
        return false;
    case CellType::Gas:
        // bubbles rise through thin liquids
        return tp.type == CellType::Liquid && tp.stickyness < 0.4f && !tp.liquid_static;
    case CellType::Fire:
        return tp.type == CellType::Gas;
    default:
        return false;
    }
}

void ChunkUpdater::swap_cells(i32 x1, i32 y1, i32 x2, i32 y2) {
    Cell& a = g.at(x1, y1);
    Cell& b = g.at(x2, y2);
    std::swap(a, b);
    a.stamp = stamp;
    b.stamp = stamp;
    wake(x1, y1);
    wake(x2, y2);
}

// ---------------------------------------------------------------------------
// fire & burning
// ---------------------------------------------------------------------------
void ChunkUpdater::ignite_cell(i32 x, i32 y) {
    Cell& c = g.at(x, y);
    const MaterialProps& p = P(c);
    c.flags |= FLAG_ON_FIRE;
    if (p.fire_hp > 0) c.hp = (u16)std::max(1, (i32)(p.fire_hp * (0.8f + 0.4f * r.unit())));
    wake(x, y);
    event(Event::CELL_IGNITED, x, y, c.material, "ignited");
}

void ChunkUpdater::try_ignite(i32 x, i32 y, f32 src_temp) {
    Cell* t = cellp(x, y);
    if (!t || t->material == MATERIAL_NONE || (t->flags & FLAG_ON_FIRE)) return;
    const MaterialProps& tp = P(*t);
    if (!tp.burnable) return;
    f32 chance = std::min(1.0f, src_temp / std::max(1.0f, tp.autoignition_temperature));
    if (r.chance(chance)) ignite_cell(x, y);
}

bool ChunkUpdater::open_neighbor(i32 x, i32 y) const {
    for (int i = 0; i < 4; ++i) {
        const Cell& n = g.cell(x + DX4[i], y + DY4[i]);
        if (!g.in_bounds(x + DX4[i], y + DY4[i])) continue;
        const MaterialProps& np = m.get(n.material);
        if (n.material == MATERIAL_NONE || np.type == CellType::Gas || np.type == CellType::Fire) return true;
    }
    return false;
}

void ChunkUpdater::emit_nearby(i32 x, i32 y, MaterialId mat) {
    // Prefer the cell above, then the upper diagonals, then the sides.
    static const i32 ox[5] = {0, -1, 1, -1, 1};
    static const i32 oy[5] = {-1, -1, -1, 0, 0};
    int start = (int)r.below(5);
    for (int k = 0; k < 5; ++k) {
        int i = (start + k) % 5;
        Cell* t = cellp(x + ox[i], y + oy[i]);
        if (t && t->material == MATERIAL_NONE) {
            put(x + ox[i], y + oy[i], mat);
            return;
        }
    }
}

void ChunkUpdater::burn_out(i32 x, i32 y) {
    Cell& c = g.at(x, y);
    const MaterialProps& p = P(c);
    MaterialId mat = c.material;
    if (p.explosive) {
        ExplosionDesc d;
        d.center = {x, y};
        d.radius = p.explosion_radius;
        d.power = p.explosion_power;
        d.fire = 0.3f;
        ctx.explosions.push_back(d);
    }
    MaterialId left = (p.on_fire_convert_to != MATERIAL_NONE && r.chance(p.burnout_convert_prob)) ? p.on_fire_convert_to : MATERIAL_NONE;
    put(x, y, left);
    event(Event::CELL_BURNED_OUT, x, y, mat, "burned_out");
}

bool ChunkUpdater::burn(i32 x, i32 y) {
    Cell& c = g.at(x, y);
    const MaterialProps& p = P(c);

    // Water-like neighbours put the fire out (permanent fire such as lava is not affected).
    if (!p.on_fire && r.chance(0.5f)) {
        int i = (int)r.below(4);
        Cell* n = cellp(x + DX4[i], y + DY4[i]);
        if (n && n->material != MATERIAL_NONE && m.get(n->material).has_tag(TAG_EXTINGUISH)) {
            c.flags &= (u8)~FLAG_ON_FIRE;
            if (r.chance(0.3f)) put(x + DX4[i], y + DY4[i], m.find_by_name("steam"));
            wake(x, y);
            return false;
        }
    }

    // burn down. Fire needs air: a pixel with no open side (buried in the
    // material itself, or under water) is starved and goes out.
    if (p.fire_hp >= 0 && !p.on_fire) {
        bool oxygen = !p.requires_oxygen || open_neighbor(x, y);
        if (!oxygen) {
            if (r.chance(0.12f)) { c.flags &= (u8)~FLAG_ON_FIRE; wake(x, y); return false; }
        } else if (c.hp > 0) {
            --c.hp;
        }
        if (c.hp == 0) { burn_out(x, y); return true; }
    }

    if (r.chance(p.generates_flames)) emit_nearby(x, y, m.find_by_name("fire"));
    if (p.generates_smoke > 0.0f && r.chance(p.generates_smoke)) emit_nearby(x, y, m.find_by_name("smoke"));

    int d = (int)r.below(8);
    try_ignite(x + DX8[d], y + DY8[d], p.temperature_of_fire);

    wake(x, y);   // keep burning pixels (and their surroundings) awake
    return false;
}

// ---------------------------------------------------------------------------
// reactions
// ---------------------------------------------------------------------------
void ChunkUpdater::apply_reaction(i32 ax, i32 ay, i32 bx, i32 by, MaterialId oa, MaterialId ob) {
    Cell& A = g.at(ax, ay);
    Cell& B = g.at(bx, by);
    MaterialId amat = A.material, bmat = B.material;
    if (oa != MAT_KEEP) {
        MaterialId to = oa == MAT_MELT ? m.get(bmat).melts_to : oa;
        put(ax, ay, to);
        event(Event::CELL_CHANGED, ax, ay, to, "reaction");
    }
    if (ob != MAT_KEEP) {
        MaterialId to = ob == MAT_MELT ? m.get(bmat).melts_to : ob;
        (void)amat;
        put(bx, by, to);
        event(Event::CELL_CHANGED, bx, by, to, "reaction");
    }
}

bool ChunkUpdater::react(i32 x, i32 y) {
    Cell& self = g.at(x, y);
    MaterialId smat = self.material;
    bool pending = false;
    int start = (int)r.below(4);
    for (int k = 0; k < 4; ++k) {
        int i = (start + k) & 3;
        i32 nx = x + DX4[i], ny = y + DY4[i];
        Cell* n = cellp(nx, ny);
        if (!n || n->material == MATERIAL_NONE || n->material == smat) continue;
        MaterialId nmat = n->material;
        const auto& fwd = m.rules_for(smat, nmat);
        const auto& rev = m.rules_for(nmat, smat);
        if (fwd.empty() && rev.empty()) continue;
        pending = true;
        for (u16 ri : fwd) {
            const Reaction& rx = m.reactions()[ri];
            if (r.chance(rx.prob)) {
                apply_reaction(x, y, nx, ny, rx.out_a, rx.out_b);
                return g.at(x, y).material != smat;
            }
        }
        for (u16 ri : rev) {
            const Reaction& rx = m.reactions()[ri];
            if (r.chance(rx.prob)) {
                apply_reaction(nx, ny, x, y, rx.out_a, rx.out_b);
                return g.at(x, y).material != smat;
            }
        }
    }
    if (pending) wake(x, y);   // a reaction is possible but did not fire yet: stay awake
    return false;
}

// ---------------------------------------------------------------------------
// motion
// ---------------------------------------------------------------------------
int ChunkUpdater::fall(i32& x, i32& y, const MaterialProps& mp, i32& vy_out) {
    Cell* cp = &g.at(x, y);
    int g8 = std::max(1, (int)(mp.liquid_gravity * 8.0f + 0.5f));
    int vy = std::min(127, (int)cp->vy + g8);
    int steps = 1 + (vy >> 3);
    bool moved = false;
    bool blocked = false;

    for (int s = 0; s < steps; ++s) {
        Cell* below = cellp(x, y + 1);
        if (below && can_enter(mp, below)) {
            if (below->material != MATERIAL_NONE && m.get(below->material).type == CellType::Liquid) {
                // sinking through a liquid is slow and kills speed
                vy = std::min(vy, 8);
                if (r.chance(0.5f)) { blocked = moved; break; }
            }
            swap_cells(x, y, x, y + 1);
            ++y;
            moved = true;
            cp = &g.at(x, y);
            continue;
        }
        if (mp.slide > 0.0f && r.chance(mp.slide)) {
            int d = r.sign();
            bool done = false;
            for (int k = 0; k < 2 && !done; ++k) {
                int dd = k == 0 ? d : -d;
                Cell* side = cellp(x + dd, y);
                Cell* diag = cellp(x + dd, y + 1);
                if (!diag || !side) continue;
                // cannot squeeze between two diagonal solids
                if (side->material != MATERIAL_NONE &&
                    (m.get(side->material).type == CellType::Solid || (side->flags & FLAG_BODY))) continue;
                if (!can_enter(mp, diag)) continue;
                swap_cells(x, y, x + dd, y + 1);
                x += dd; ++y;
                moved = true;
                cp = &g.at(x, y);
                done = true;
            }
            if (done) continue;
        }
        blocked = moved;
        break;
    }
    if (!moved) {
        cp->vy = 0;
        vy_out = 0;
        return 0;
    }
    vy_out = vy;
    cp->vy = (i8)(blocked ? 0 : vy);
    return blocked ? 2 : 1;
}

void ChunkUpdater::powder(i32 x, i32 y, const MaterialProps& mp) {
    i32 vy = 0;
    fall(x, y, mp, vy);
}

void ChunkUpdater::flow(i32 x, i32 y, const MaterialProps& mp) {
    Cell* cp = &g.at(x, y);
    if (mp.liquid_static) return;
    if (r.chance(mp.stickyness)) { cp->vx = 0; return; }
    int vx = cp->vx;
    int dir = vx != 0 ? (vx > 0 ? 1 : -1) : r.sign();
    int dist = mp.flow_distance + std::abs(vx) / 8;
    for (int attempt = 0; attempt < 2; ++attempt) {
        int best = 0;
        for (int i = 1; i <= dist; ++i) {
            Cell* t = cellp(x + dir * i, y);
            if (!t || !can_enter(mp, t)) break;
            best = i;
            Cell* tb = cellp(x + dir * i, y + 1);
            if (tb && can_enter(mp, tb)) break;   // ledge: stop here and drop next frame
        }
        if (best > 0) {
            swap_cells(x, y, x + dir * best, y);
            Cell& moved = g.at(x + dir * best, y);
            moved.vx = (i8)(dir * (int)(std::abs(vx) * mp.liquid_damping));
            return;
        }
        dir = -dir;
        vx = 0;
    }
    cp->vx = 0;
}

void ChunkUpdater::liquid(i32 x, i32 y, const MaterialProps& mp) {
    if (mp.liquid_static) return;
    i32 vy = 0;
    int code = fall(x, y, mp, vy);
    if (code == 1) return;
    if (code == 2 && vy >= 12) {
        // landing: convert some of the fall speed into sideways splash
        Cell& c = g.at(x, y);
        c.vx = (i8)(r.sign() * std::min(100, (int)(vy * mp.liquid_damping)));
    }
    flow(x, y, mp);
}

void ChunkUpdater::gas(i32 x, i32 y, const MaterialProps& mp) {
    Cell* cp = &g.at(x, y);
    if (mp.lifetime > 0) {
        if (cp->hp > 0) --cp->hp;
        if (cp->hp == 0) {
            MaterialId to = (mp.lifetime_end_to != MATERIAL_NONE && r.chance(mp.lifetime_end_prob))
                                ? mp.lifetime_end_to : MATERIAL_NONE;
            put(x, y, to);
            return;
        }
    }
    wake(x, y);   // gases never sleep: they keep drifting
    float roll = r.unit();
    i32 cand[6][2];
    int n = 0;
    if (roll < mp.gas_up) {
        int d = r.sign();
        int straight = (int)r.below(2);
        if (straight) { cand[n][0] = x;     cand[n][1] = y - 1; ++n; }
        cand[n][0] = x + d; cand[n][1] = y - 1; ++n;
        cand[n][0] = x - d; cand[n][1] = y - 1; ++n;
        if (!straight) { cand[n][0] = x; cand[n][1] = y - 1; ++n; }
        cand[n][0] = x + d; cand[n][1] = y; ++n;
    } else if (roll < mp.gas_up + (1.0f - mp.gas_up) * mp.gas_side) {
        int d = r.sign();
        cand[n][0] = x + d; cand[n][1] = y; ++n;
        cand[n][0] = x - d; cand[n][1] = y; ++n;
    } else if (r.chance(0.08f)) {
        int d = r.sign();
        cand[n][0] = x + d; cand[n][1] = y + 1; ++n;
    }
    for (int i = 0; i < n; ++i) {
        Cell* t = cellp(cand[i][0], cand[i][1]);
        if (t && can_enter(mp, t)) {
            swap_cells(x, y, cand[i][0], cand[i][1]);
            return;
        }
    }
}

void ChunkUpdater::flame(i32 x, i32 y, const MaterialProps& mp) {
    Cell* cp = &g.at(x, y);
    wake(x, y);
    if (cp->hp > 0) --cp->hp;
    if (cp->hp <= 1) {
        put(x, y, r.chance(0.25f) ? m.find_by_name("smoke") : MATERIAL_NONE);
        return;
    }
    int d = (int)r.below(8);
    try_ignite(x + DX8[d], y + DY8[d], mp.temperature_of_fire);

    // flames flicker upward
    i32 cand[4][2];
    int n = 0;
    int s = r.sign();
    if (r.chance(0.65f)) {
        cand[n][0] = x;     cand[n][1] = y - 1; ++n;
        cand[n][0] = x + s; cand[n][1] = y - 1; ++n;
    } else {
        cand[n][0] = x + s; cand[n][1] = y; ++n;
        cand[n][0] = x - s; cand[n][1] = y; ++n;
    }
    for (int i = 0; i < n; ++i) {
        Cell* t = cellp(cand[i][0], cand[i][1]);
        if (t && can_enter(mp, t)) {
            swap_cells(x, y, cand[i][0], cand[i][1]);
            return;
        }
    }
}

void ChunkUpdater::update_cell(i32 x, i32 y) {
    Cell& c = g.at(x, y);
    if (c.material == MATERIAL_NONE || c.stamp == stamp) return;
    c.stamp = stamp;
    ++ctx.updated;
    const MaterialProps& mp = P(c);

    if (c.flags & FLAG_ON_FIRE) {
        if (burn(x, y)) return;
    }
    if (m.may_react(c.material)) {
        if (react(x, y)) return;
    }
    if (c.flags & FLAG_BODY) return;

    switch (mp.type) {
    case CellType::Powder: powder(x, y, mp); break;
    case CellType::Liquid: liquid(x, y, mp); break;
    case CellType::Gas:    gas(x, y, mp);    break;
    case CellType::Fire:   flame(x, y, mp);  break;
    default: break;
    }
}

// ===========================================================================
// Simulation
// ===========================================================================
Simulation::Simulation() : m_grid(128, 128) {}
Simulation::Simulation(i32 width, i32 height) : m_grid(width, height) {}

void Simulation::on_event(EventCallback cb) { m_event_listeners.push_back(std::move(cb)); }

void Simulation::emit_event(Event e) {
    e.tick = m_tick;
    if (m_in_advance) { m_pending_events.push_back(std::move(e)); return; }
    for (auto& cb : m_event_listeners) cb(e);
}

void Simulation::step(f32 dt) {
    m_accumulator += dt;
    int substeps = 0;
    while (m_accumulator >= TICK_DT && substeps < MAX_SUBSTEPS) {
        advance();
        m_accumulator -= TICK_DT;
        ++substeps;
    }
    if (m_accumulator > TICK_DT * MAX_SUBSTEPS) m_accumulator = TICK_DT * MAX_SUBSTEPS;
}

void Simulation::advance() {
    m_in_advance = true;
    m_materials.finalize();
    ++m_tick;
    const u8 stamp = (u8)(m_tick % 255 + 1);
    { u32 lost = m_stats.particles_lost; m_stats = {}; m_stats.particles_lost = lost; }

    m_grid.begin_frame();
    run_chunks(stamp);

    // Explosions are applied serially, after all chunks: they touch far more
    // than the 32 px that a chunk worker is allowed to modify.
    std::vector<ExplosionDesc> ex;
    ex.swap(m_pending_explosions);
    for (const auto& d : ex) process_explosion(d);

    update_particles();
    m_stats.particles = (u32)m_particles.size();
    for (auto& hook : m_post_hooks) hook();

    m_in_advance = false;
    std::vector<Event> evs;
    evs.swap(m_pending_events);
    for (const auto& e : evs)
        for (auto& cb : m_event_listeners) cb(e);
}

void Simulation::run_chunks(u8 stamp) {
    const i32 cxn = m_grid.chunks_x(), cyn = m_grid.chunks_y();
    std::vector<ChunkCtx> ctxs((size_t)cxn * cyn);
    const bool ltr = (m_tick & 1) != 0;

    for (int pass = 0; pass < 4; ++pass) {
        // Checkerboard passes: chunks of one pass are >= 64 px apart, and a pixel
        // never moves more than 32 px, so workers never touch the same pixel.
        std::vector<i32> list;
        for (i32 cy = 0; cy < cyn; ++cy)
            for (i32 cx = 0; cx < cxn; ++cx)
                if ((cx & 1) == (pass & 1) && (cy & 1) == (pass >> 1))
                    list.push_back(cy * cxn + cx);

        auto work = [&](i32 idx) {
            i32 cx = idx % cxn, cy = idx / cxn;
            Chunk& ch = m_grid.chunk_at(cx, cy);
            DirtyRect rect = ch.cur;
            if (rect.empty()) return;
            ChunkCtx& cc = ctxs[(size_t)idx];
            cc.cx = cx; cc.cy = cy;
            cc.rng.reseed(m_seed * 0x9E3779B97F4A7C15ull ^ (u64)m_tick * 0xD1B54A32D192ED03ull ^ (u64)(idx + 1) * 0x8CB92BA72F3D8DD7ull);
            ChunkUpdater up(*this, cc, stamp);
            const i32 xmin = std::max(rect.x0, cx * CHUNK_SIZE);
            const i32 xmax = std::min(rect.x1, std::min(m_grid.width(), (cx + 1) * CHUNK_SIZE) - 1);
            const i32 ymin = std::max(rect.y0, cy * CHUNK_SIZE);
            const i32 ymax = std::min(rect.y1, std::min(m_grid.height(), (cy + 1) * CHUNK_SIZE) - 1);
            for (i32 y = ymax; y >= ymin; --y) {
                if (ltr) for (i32 x = xmin; x <= xmax; ++x) up.update_cell(x, y);
                else     for (i32 x = xmax; x >= xmin; --x) up.update_cell(x, y);
            }
        };

        if (m_threads <= 1 || list.size() < 2) {
            for (i32 idx : list) work(idx);
        } else {
            std::atomic<size_t> next{0};
            auto worker = [&]() {
                for (;;) {
                    size_t i = next.fetch_add(1);
                    if (i >= list.size()) break;
                    work(list[i]);
                }
            };
            std::vector<std::thread> pool;
            const i32 n = std::min<i32>(m_threads, (i32)list.size());
            for (i32 t = 1; t < n; ++t) pool.emplace_back(worker);
            worker();
            for (auto& t : pool) t.join();
        }

        // merge results in chunk order (deterministic)
        for (i32 idx : list) {
            ChunkCtx& cc = ctxs[(size_t)idx];
            m_stats.cells_updated += cc.updated;
            if (cc.updated) ++m_stats.active_chunks;
            for (auto& e : cc.events) m_pending_events.push_back(std::move(e));
            for (auto& d : cc.explosions) m_pending_explosions.push_back(d);
            cc.events.clear();
            cc.explosions.clear();
            cc.updated = 0;
        }
    }
}

// ---------------------------------------------------------------------------
// editing helpers
// ---------------------------------------------------------------------------
Cell Simulation::make_cell(MaterialId mat) { return build_cell(m_materials, m_rng, mat); }

MaterialId Simulation::pixel_material(i32 x, i32 y) const { return m_grid.cell(x, y).material; }

void Simulation::set_pixel(i32 x, i32 y, MaterialId mat, f32 temperature) {
    if (!m_grid.in_bounds(x, y)) return;
    MaterialId old = m_grid.cell(x, y).material;
    Cell c = build_cell(m_materials, m_rng, mat, m_grid.cell(x, y).variant, true);
    if (temperature >= 500.0f && m_materials[mat].burnable) {
        c.flags |= FLAG_ON_FIRE;
        c.hp = (u16)std::max(1, m_materials[mat].fire_hp);
    }
    m_grid.set_cell(x, y, c);
    if (old != mat) {
        Event e; e.type = Event::CELL_CHANGED; e.pos = {x, y}; e.material = mat; e.label = "set";
        emit_event(std::move(e));
    }
}

void Simulation::ignite(i32 x, i32 y) {
    if (!m_grid.in_bounds(x, y)) return;
    Cell& c = m_grid.at(x, y);
    const MaterialProps& p = m_materials[c.material];
    if (c.material == MATERIAL_NONE || !p.burnable) return;
    c.flags |= FLAG_ON_FIRE;
    c.hp = (u16)std::max(1, p.fire_hp);
    m_grid.wake(x, y);
}

void Simulation::fill_circle(i32 cx, i32 cy, i32 r, MaterialId mat) {
    for (i32 y = cy - r; y <= cy + r; ++y)
        for (i32 x = cx - r; x <= cx + r; ++x)
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) set_pixel(x, y, mat);
}

void Simulation::fill_rect(i32 x0, i32 y0, i32 x1, i32 y1, MaterialId mat) {
    for (i32 y = y0; y <= y1; ++y)
        for (i32 x = x0; x <= x1; ++x) set_pixel(x, y, mat);
}

// ---------------------------------------------------------------------------
// particles
// ---------------------------------------------------------------------------
static constexpr size_t MAX_PARTICLES = 40000;

void Simulation::spawn_particle(const Particle& p) {
    if (m_particles.size() >= MAX_PARTICLES) return;
    m_particles.push_back(p);
}

void Simulation::emit(f32 x, f32 y, f32 vx, f32 vy, MaterialId mat, i32 count, f32 spread, bool on_fire) {
    for (i32 i = 0; i < count; ++i) {
        Particle p;
        p.pos = {x, y};
        p.vel = {vx + (m_rng.unit() - 0.5f) * 2.0f * spread * 4.0f, vy + (m_rng.unit() - 0.5f) * 2.0f * spread * 4.0f};
        p.material = mat;
        p.on_fire = on_fire;
        p.ignites = on_fire || mat == m_materials.find_by_name("fire") || mat == m_materials.find_by_name("lava");
        p.variant = (u8)m_rng.below(256);
        spawn_particle(p);
    }
}

void Simulation::update_particles() {
    const f32 GRAV = 0.18f;
    const MaterialId fire = m_materials.find_by_name("fire");
    size_t out = 0;
    for (size_t i = 0; i < m_particles.size(); ++i) {
        Particle p = m_particles[i];
        p.vel.y = std::min(p.vel.y + GRAV, 14.0f);
        bool alive = true;
        bool settle_here = false;
        if (p.life == 0 || --p.life == 0) settle_here = true;

        i32 px = (i32)std::floor(p.pos.x), py = (i32)std::floor(p.pos.y);
        i32 steps = (i32)std::ceil(std::max(std::fabs(p.vel.x), std::fabs(p.vel.y)));
        if (steps < 1) steps = 1;
        Vec2f stepv = p.vel / (f32)steps;
        i32 prevx = px, prevy = py;

        auto deposit = [&](i32 sx, i32 sy, i32 hx, i32 hy) {
            // find a free cell at/around the last free position
            i32 dx = sx, dy = sy;
            bool found = m_grid.in_bounds(dx, dy) && m_grid.at(dx, dy).material == MATERIAL_NONE;
            for (i32 rad = 1; rad <= 48 && !found; ++rad) {
                for (i32 oy = -rad; oy <= rad && !found; ++oy)
                    for (i32 ox = -rad; ox <= rad && !found; ++ox) {
                        if (std::max(std::abs(ox), std::abs(oy)) != rad) continue;
                        i32 nx = hx + ox, ny = hy + oy;
                        if (m_grid.in_bounds(nx, ny) && m_grid.at(nx, ny).material == MATERIAL_NONE) { dx = nx; dy = ny; found = true; }
                    }
            }
            if (!found) { ++m_stats.particles_lost; return; }
            Cell c = build_cell(m_materials, m_rng, p.material, p.variant, true);
            if (p.on_fire && m_materials[p.material].burnable) { c.flags |= FLAG_ON_FIRE; c.hp = (u16)std::max(1, m_materials[p.material].fire_hp); }
            m_grid.set_cell(dx, dy, c);
        };

        if (settle_here) {
            deposit(px, py, px, py);
            continue;
        }

        for (i32 k = 1; k <= steps; ++k) {
            Vec2f q = p.pos + stepv * (f32)k;
            i32 cx = (i32)std::floor(q.x), cy = (i32)std::floor(q.y);
            if (cx == prevx && cy == prevy) continue;
            if (!m_grid.in_bounds(cx, cy)) { alive = false; ++m_stats.particles_lost; break; }
            Cell& t = m_grid.at(cx, cy);
            if (t.material == MATERIAL_NONE) { prevx = cx; prevy = cy; continue; }
            // hit something
            const MaterialProps& tp = m_materials[t.material];
            if ((p.ignites || p.on_fire) && tp.burnable && !(t.flags & FLAG_ON_FIRE) && m_rng.chance(0.6f)) {
                t.flags |= FLAG_ON_FIRE;
                t.hp = (u16)std::max(1, tp.fire_hp);
                m_grid.wake(cx, cy);
            }
            if (p.material == fire) {
                if (m_grid.in_bounds(prevx, prevy) && m_grid.at(prevx, prevy).material == MATERIAL_NONE)
                    m_grid.set_cell(prevx, prevy, build_cell(m_materials, m_rng, fire));
            } else {
                deposit(prevx, prevy, prevx, prevy);
            }
            alive = false;
            break;
        }
        if (!alive) continue;
        p.pos = p.pos + p.vel;
        m_particles[out++] = p;
    }
    m_particles.resize(out);
}

// ---------------------------------------------------------------------------
// explosions
// ---------------------------------------------------------------------------
void Simulation::explode(const ExplosionDesc& d) {
    if (m_in_advance) m_pending_explosions.push_back(d);
    else process_explosion(d);
}

void Simulation::process_explosion(const ExplosionDesc& d) {
    const i32 R = std::max(1, d.radius);
    const MaterialId fire = m_materials.find_by_name("fire");
    const MaterialId smoke = m_materials.find_by_name("smoke");
    const MaterialId gravel = m_materials.find_by_name("gravel");

    for (i32 dy = -R; dy <= R; ++dy) {
        for (i32 dx = -R; dx <= R; ++dx) {
            i32 d2 = dx * dx + dy * dy;
            if (d2 > R * R) continue;
            i32 x = d.center.x + dx, y = d.center.y + dy;
            if (!m_grid.in_bounds(x, y)) continue;
            Cell& c = m_grid.at(x, y);
            const f32 dist = std::sqrt((f32)d2);
            const f32 falloff = 1.0f - 0.35f * (dist / (f32)R);
            const f32 eff = d.power * falloff;

            auto crater_fx = [&]() {
                if (m_rng.chance(d.fire * 0.25f * falloff)) m_grid.set_cell(x, y, build_cell(m_materials, m_rng, fire));
                else if (m_rng.chance(0.04f)) m_grid.set_cell(x, y, build_cell(m_materials, m_rng, smoke));
            };

            if (c.material == MATERIAL_NONE) { crater_fx(); continue; }
            if (c.flags & FLAG_BODY) continue;      // rigid bodies are damaged by the callback below
            const MaterialProps& mp = m_materials[c.material];
            Vec2f dir = dist > 0.01f ? Vec2f{(f32)dx / dist, (f32)dy / dist} : Vec2f{0.0f, -1.0f};

            switch (mp.type) {
            case CellType::Solid:
                if ((f32)mp.durability <= eff) {
                    MaterialId debris = (mp.has_tag(TAG_CORRODIBLE) && !mp.burnable) ? gravel : MATERIAL_NONE;
                    m_grid.set_cell(x, y, Cell{});
                    if (debris != MATERIAL_NONE && m_rng.chance(d.debris)) {
                        Particle p; p.pos = {(f32)x + 0.5f, (f32)y + 0.5f};
                        f32 sp = (2.0f + m_rng.unit() * 6.0f) * falloff;
                        p.vel = {dir.x * sp, dir.y * sp - 1.5f};
                        p.material = debris; p.variant = (u8)m_rng.below(256);
                        spawn_particle(p);
                    }
                    crater_fx();
                } else if (mp.burnable && m_rng.chance(0.35f * falloff)) {
                    c.flags |= FLAG_ON_FIRE;
                    c.hp = (u16)std::max(1, mp.fire_hp);
                    m_grid.wake(x, y);
                }
                break;
            case CellType::Powder:
            case CellType::Liquid: {
                if (m_particles.size() >= MAX_PARTICLES) break;   // too busy: leave the pixel alone
                MaterialId mat = c.material;
                bool burning = (c.flags & FLAG_ON_FIRE) != 0;
                u8 var = c.variant;
                m_grid.set_cell(x, y, Cell{});
                {
                    Particle p; p.pos = {(f32)x + 0.5f, (f32)y + 0.5f};
                    f32 sp = (3.0f + m_rng.unit() * 7.0f) * falloff;
                    p.vel = {dir.x * sp, dir.y * sp - 1.0f};
                    p.material = mat; p.on_fire = burning; p.variant = var;
                    spawn_particle(p);
                }
                crater_fx();
                break;
            }
            case CellType::Gas:
            case CellType::Fire:
                m_grid.set_cell(x, y, Cell{});
                crater_fx();
                break;
            default: break;
            }
        }
    }

    Event e; e.type = Event::EXPLOSION; e.pos = d.center; e.value = d.power; e.label = "explosion";
    emit_event(std::move(e));
    for (auto& cb : m_explosion_cbs) cb(d);
}

} // namespace vampphysics
