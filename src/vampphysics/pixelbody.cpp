#include "vampphysics/pixelbody.h"
#include <box2d/box2d.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>

namespace vampphysics {

// ===========================================================================
// Shape generation: bitmap -> outline loops -> simplified -> triangles
// ===========================================================================
namespace {

struct Pt { f32 x, y; };

enum Dir { E = 0, S = 1, W = 2, N = 3 };
const int DXD[4] = {1, 0, -1, 0};
const int DYD[4] = {0, 1, 0, -1};

// Boundary edges with the solid on the right-hand side, then linked into loops.
// "Prefer the right turn" keeps diagonally touching pixels as separate loops.
std::vector<std::vector<Pt>> trace_loops(const std::vector<u8>& mask, i32 w, i32 h) {
    const i32 pw = w + 1;
    std::vector<u8> out((size_t)pw * (size_t)(h + 1), 0);
    auto solid = [&](i32 x, i32 y) { return x >= 0 && y >= 0 && x < w && y < h && mask[(size_t)y * w + x] != 0; };
    for (i32 y = 0; y < h; ++y) {
        for (i32 x = 0; x < w; ++x) {
            if (!solid(x, y)) continue;
            if (!solid(x, y - 1)) out[(size_t)y * pw + x]             |= 1 << E;   // top
            if (!solid(x + 1, y)) out[(size_t)y * pw + x + 1]         |= 1 << S;   // right
            if (!solid(x, y + 1)) out[(size_t)(y + 1) * pw + x + 1]   |= 1 << W;   // bottom
            if (!solid(x - 1, y)) out[(size_t)(y + 1) * pw + x]       |= 1 << N;   // left
        }
    }
    std::vector<std::vector<Pt>> loops;
    for (i32 sy = 0; sy <= h; ++sy) {
        for (i32 sx = 0; sx <= w; ++sx) {
            while (out[(size_t)sy * pw + sx]) {
                u8 m = out[(size_t)sy * pw + sx];
                int d = 0;
                while (!(m & (1 << d))) ++d;
                std::vector<Pt> loop;
                i32 cx = sx, cy = sy;
                for (;;) {
                    out[(size_t)cy * pw + cx] &= (u8)~(1 << d);
                    loop.push_back({(f32)cx, (f32)cy});
                    cx += DXD[d]; cy += DYD[d];
                    if (cx == sx && cy == sy) break;
                    u8 mm = out[(size_t)cy * pw + cx];
                    int nd = -1;
                    const int pref[3] = {(d + 1) & 3, d, (d + 3) & 3};
                    for (int k = 0; k < 3; ++k) if (mm & (1 << pref[k])) { nd = pref[k]; break; }
                    if (nd < 0) break;   // cannot happen for a valid boundary
                    d = nd;
                }
                loops.push_back(std::move(loop));
            }
        }
    }
    return loops;
}

f32 signed_area(const std::vector<Pt>& p) {
    f64 a = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const Pt& u = p[i]; const Pt& v = p[(i + 1) % p.size()];
        a += (f64)u.x * v.y - (f64)v.x * u.y;
    }
    return (f32)(a * 0.5);
}

f32 dist_to_segment(Pt p, Pt a, Pt b) {
    f32 dx = b.x - a.x, dy = b.y - a.y;
    f32 l2 = dx * dx + dy * dy;
    if (l2 < 1e-9f) return std::hypot(p.x - a.x, p.y - a.y);
    f32 t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0.0f, 1.0f);
    return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

void rdp(const std::vector<Pt>& pts, size_t i0, size_t i1, f32 eps, std::vector<bool>& keep) {
    if (i1 <= i0 + 1) return;
    f32 best = -1; size_t bi = i0;
    for (size_t i = i0 + 1; i < i1; ++i) {
        f32 d = dist_to_segment(pts[i], pts[i0], pts[i1]);
        if (d > best) { best = d; bi = i; }
    }
    if (best > eps) {
        keep[bi] = true;
        rdp(pts, i0, bi, eps, keep);
        rdp(pts, bi, i1, eps, keep);
    }
}

std::vector<Pt> simplify_loop(const std::vector<Pt>& loop, f32 eps) {
    if (loop.size() <= 4) return loop;
    // split the closed loop at the point farthest from point 0
    size_t far = 0; f32 bd = -1;
    for (size_t i = 1; i < loop.size(); ++i) {
        f32 d = std::hypot(loop[i].x - loop[0].x, loop[i].y - loop[0].y);
        if (d > bd) { bd = d; far = i; }
    }
    std::vector<Pt> chain1(loop.begin(), loop.begin() + far + 1);
    std::vector<Pt> chain2(loop.begin() + far, loop.end());
    chain2.push_back(loop[0]);
    std::vector<bool> k1(chain1.size(), false), k2(chain2.size(), false);
    k1.front() = k1.back() = true; k2.front() = k2.back() = true;
    rdp(chain1, 0, chain1.size() - 1, eps, k1);
    rdp(chain2, 0, chain2.size() - 1, eps, k2);
    std::vector<Pt> out;
    for (size_t i = 0; i < chain1.size(); ++i) if (k1[i]) out.push_back(chain1[i]);
    for (size_t i = 1; i + 1 < chain2.size(); ++i) if (k2[i]) out.push_back(chain2[i]);
    if (out.size() < 3) return loop;
    return out;
}

f32 cross3(Pt a, Pt b, Pt c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

bool in_tri(Pt p, Pt a, Pt b, Pt c) {
    f32 d1 = cross3(a, b, p), d2 = cross3(b, c, p), d3 = cross3(c, a, p);
    const f32 e = 1e-5f;
    bool neg = d1 < -e || d2 < -e || d3 < -e;
    bool pos = d1 > e || d2 > e || d3 > e;
    // strictly inside = all three strictly positive (polygon is CCW in the numeric sense)
    return !(neg) && d1 > e && d2 > e && d3 > e && pos;
}

void ear_clip(std::vector<Pt> poly, std::vector<Tri>& out) {
    if (poly.size() < 3) return;
    if (signed_area(poly) < 0) std::reverse(poly.begin(), poly.end());
    std::vector<int> idx(poly.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = (int)i;
    int guard = 0;
    while (idx.size() > 3 && guard++ < 100000) {
        bool found = false;
        const size_t n = idx.size();
        for (size_t i = 0; i < n; ++i) {
            int ia = idx[(i + n - 1) % n], ib = idx[i], ic = idx[(i + 1) % n];
            Pt a = poly[ia], b = poly[ib], c = poly[ic];
            if (cross3(a, b, c) <= 1e-6f) continue;   // reflex or collinear
            bool ok = true;
            for (size_t j = 0; j < n && ok; ++j) {
                int ip = idx[j];
                if (ip == ia || ip == ib || ip == ic) continue;
                Pt p = poly[ip];
                if ((p.x == a.x && p.y == a.y) || (p.x == b.x && p.y == b.y) || (p.x == c.x && p.y == c.y)) continue;
                if (in_tri(p, a, b, c)) ok = false;
            }
            if (!ok) continue;
            out.push_back({{a.x, b.x, c.x}, {a.y, b.y, c.y}});
            idx.erase(idx.begin() + (long)i);
            found = true;
            break;
        }
        if (!found) {
            // degenerate geometry: drop the flattest vertex and carry on
            size_t worst = 0; f32 wv = 1e30f;
            for (size_t i = 0; i < n; ++i) {
                f32 c = std::fabs(cross3(poly[idx[(i + n - 1) % n]], poly[idx[i]], poly[idx[(i + 1) % n]]));
                if (c < wv) { wv = c; worst = i; }
            }
            idx.erase(idx.begin() + (long)worst);
        }
    }
    if (idx.size() == 3) {
        Pt a = poly[idx[0]], b = poly[idx[1]], c = poly[idx[2]];
        if (std::fabs(cross3(a, b, c)) > 1e-6f) out.push_back({{a.x, b.x, c.x}, {a.y, b.y, c.y}});
    }
}

} // namespace

std::vector<Tri> triangulate_mask(const std::vector<u8>& mask, i32 w, i32 h, f32 epsilon) {
    std::vector<Tri> tris;
    for (auto& loop : trace_loops(mask, w, h)) {
        if (signed_area(loop) <= 0.0f) continue;   // holes are filled
        ear_clip(simplify_loop(loop, epsilon), tris);
    }
    return tris;
}

// ===========================================================================
// bodies
// ===========================================================================
struct PixelBodySystem::Body {
    BodyId id = BODY_NONE;
    b2Body* b2 = nullptr;
    i32 w = 0, h = 0;
    std::vector<MaterialId> pix;
    std::vector<u8> variant;
    std::vector<u16> hp;
    std::vector<u8> flags;
    Vec2f com{};                         // centre of mass in bitmap pixel coordinates
    f32 radius = 0;                      // furthest pixel corner from com
    std::vector<std::pair<i32, i32>> drawn;   // (grid cell index, pixel index)
    bool is_drawn = false;
    bool dead = false;
    i32 count = 0;
};

struct PixelBodySystem::Terrain {
    b2Body* b2 = nullptr;
    u64 hash = 0;
};

namespace {

Vec2f compute_com(const MaterialSystem& ms, const std::vector<MaterialId>& pix, i32 w, i32 h, f32& radius, i32& count) {
    f64 sx = 0, sy = 0, sm = 0;
    count = 0;
    for (i32 j = 0; j < h; ++j) for (i32 i = 0; i < w; ++i) {
        MaterialId m = pix[(size_t)j * w + i];
        if (m == MATERIAL_NONE) continue;
        f32 d = std::max(0.05f, ms[m].body_density);
        sx += d * (i + 0.5); sy += d * (j + 0.5); sm += d;
        ++count;
    }
    Vec2f com = sm > 0 ? Vec2f{(f32)(sx / sm), (f32)(sy / sm)} : Vec2f{w * 0.5f, h * 0.5f};
    radius = 0;
    for (i32 j = 0; j < h; ++j) for (i32 i = 0; i < w; ++i) {
        if (pix[(size_t)j * w + i] == MATERIAL_NONE) continue;
        for (int cx = 0; cx < 2; ++cx) for (int cy = 0; cy < 2; ++cy)
            radius = std::max(radius, std::hypot(i + cx - com.x, j + cy - com.y));
    }
    return com;
}

} // namespace

PixelBodySystem::PixelBodySystem(Simulation& sim, PixelBodyConfig cfg) : m_sim(sim), m_cfg(cfg) {
    m_world = std::make_unique<b2World>(b2Vec2(0.0f, m_cfg.gravity_px / m_cfg.pixels_per_meter));
    m_world->SetAllowSleeping(true);
    m_sim.add_post_step_hook([this]() { step(); });
    m_sim.on_explosion([this](const ExplosionDesc& d) { on_explosion(d); });
}

PixelBodySystem::~PixelBodySystem() = default;

PixelBodySystem::Body* PixelBodySystem::find(BodyId id) {
    for (auto& b : m_bodies) if (b->id == id && !b->dead) return b.get();
    return nullptr;
}
const PixelBodySystem::Body* PixelBodySystem::find(BodyId id) const {
    for (auto& b : m_bodies) if (b->id == id && !b->dead) return b.get();
    return nullptr;
}

void PixelBodySystem::build_shapes(Body& b) {
    const f32 ppm = m_cfg.pixels_per_meter;
    while (b2Fixture* f = b.b2->GetFixtureList()) b.b2->DestroyFixture(f);
    std::vector<u8> mask((size_t)b.w * b.h);
    for (size_t i = 0; i < mask.size(); ++i) mask[i] = b.pix[i] != MATERIAL_NONE;
    auto tris = triangulate_mask(mask, b.w, b.h);
    int made = 0;
    for (const Tri& t : tris) {
        b2Vec2 v[3];
        for (int k = 0; k < 3; ++k) v[k].Set((t.x[k] - b.com.x) / ppm, (t.y[k] - b.com.y) / ppm);
        f32 area = std::fabs((v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y)) * 0.5f;
        if (area < 0.0004f) continue;   // < 0.04 px^2: sliver, Box2D would reject it
        // material of the pixel under the centroid decides density / friction
        f32 cx = (t.x[0] + t.x[1] + t.x[2]) / 3.0f, cy = (t.y[0] + t.y[1] + t.y[2]) / 3.0f;
        i32 pi = std::clamp((i32)std::floor(cx), 0, b.w - 1), pj = std::clamp((i32)std::floor(cy), 0, b.h - 1);
        MaterialId m = b.pix[(size_t)pj * b.w + pi];
        if (m == MATERIAL_NONE) {   // centroid fell on a notch: use any neighbour
            for (int d = 0; d < 9 && m == MATERIAL_NONE; ++d) {
                i32 ni = std::clamp(pi + d % 3 - 1, 0, b.w - 1), nj = std::clamp(pj + d / 3 - 1, 0, b.h - 1);
                m = b.pix[(size_t)nj * b.w + ni];
            }
        }
        const MaterialProps& mp = m_sim.materials()[m];
        b2PolygonShape shape;
        shape.Set(v, 3);
        if (shape.m_count < 3) continue;
        b2FixtureDef fd;
        fd.shape = &shape;
        fd.density = std::max(0.05f, mp.body_density);
        fd.friction = mp.solid_friction;
        fd.restitution = mp.solid_restitution;
        fd.restitutionThreshold = 8.0f;   // one frame of our gravity is ~1 m/s: do not bounce resting contacts
        b.b2->CreateFixture(&fd);
        ++made;
    }
    if (made == 0) {   // degenerate bitmap: fall back to its bounding box
        b2PolygonShape box;
        box.SetAsBox(std::max(0.05f, b.w * 0.5f / ppm), std::max(0.05f, b.h * 0.5f / ppm), b2Vec2(((b.w * 0.5f) - b.com.x) / ppm, ((b.h * 0.5f) - b.com.y) / ppm), 0.0f);
        b.b2->CreateFixture(&box, 1.0f);
    }
    b.b2->ResetMassData();
}

BodyId PixelBodySystem::create(Vec2f center_world, f32 angle, i32 w, i32 h, std::vector<MaterialId> pix,
                               std::vector<u8> variant, std::vector<u16> hp, std::vector<u8> flags, Vec2f vel, f32 angvel) {
    auto b = std::make_unique<Body>();
    b->id = m_next_id++;
    b->w = w; b->h = h;
    b->pix = std::move(pix);
    b->variant = std::move(variant);
    b->hp = std::move(hp);
    b->flags = std::move(flags);
    b->com = compute_com(m_sim.materials(), b->pix, w, h, b->radius, b->count);
    const f32 ppm = m_cfg.pixels_per_meter;
    b2BodyDef bd;
    bd.type = b2_dynamicBody;
    bd.position.Set(center_world.x / ppm, center_world.y / ppm);
    bd.angle = angle;
    bd.linearVelocity.Set(vel.x / ppm, vel.y / ppm);
    bd.angularVelocity = angvel;
    bd.allowSleep = true;
    bd.linearDamping = 0.02f;
    bd.angularDamping = 0.05f;
    b->b2 = m_world->CreateBody(&bd);
    b->b2->GetUserData().pointer = (uintptr_t)b->id;
    build_shapes(*b);
    BodyId id = b->id;
    m_bodies.push_back(std::move(b));
    return id;
}

BodyId PixelBodySystem::spawn(Vec2f top_left, i32 w, i32 h, const std::vector<MaterialId>& pix, f32 angle) {
    if ((size_t)w * h != pix.size() || w <= 0 || h <= 0) return BODY_NONE;
    f32 radius; i32 count;
    Vec2f com = compute_com(m_sim.materials(), pix, w, h, radius, count);
    if (count == 0) return BODY_NONE;
    std::vector<u8> var(pix.size()), fl(pix.size(), 0);
    std::vector<u16> hp(pix.size(), 0);
    for (size_t i = 0; i < pix.size(); ++i) {
        var[i] = (u8)m_sim.rng().below(256);
        if (pix[i] != MATERIAL_NONE && m_sim.materials()[pix[i]].on_fire) fl[i] = FLAG_ON_FIRE;
    }
    return create({top_left.x + com.x, top_left.y + com.y}, angle, w, h, pix, var, hp, fl, {0, 0}, 0.0f);
}

BodyId PixelBodySystem::spawn_rect(i32 x, i32 y, i32 w, i32 h, MaterialId mat) {
    return spawn({(f32)x, (f32)y}, w, h, std::vector<MaterialId>((size_t)w * h, mat));
}

BodyId PixelBodySystem::spawn_disc(i32 cx, i32 cy, i32 r, MaterialId mat) {
    i32 d = r * 2 + 1;
    std::vector<MaterialId> pix((size_t)d * d, MATERIAL_NONE);
    for (i32 j = 0; j < d; ++j) for (i32 i = 0; i < d; ++i)
        if ((i - r) * (i - r) + (j - r) * (j - r) <= r * r) pix[(size_t)j * d + i] = mat;
    return spawn({(f32)(cx - r), (f32)(cy - r)}, d, d, pix);
}

BodyId PixelBodySystem::extract_region(i32 x0, i32 y0, i32 x1, i32 y1) {
    i32 w = x1 - x0 + 1, h = y1 - y0 + 1;
    if (w <= 0 || h <= 0) return BODY_NONE;
    std::vector<MaterialId> pix((size_t)w * h, MATERIAL_NONE);
    std::vector<u8> var((size_t)w * h, 0), fl((size_t)w * h, 0);
    std::vector<u16> hp((size_t)w * h, 0);
    f32 radius; i32 count = 0;
    for (i32 y = y0; y <= y1; ++y) for (i32 x = x0; x <= x1; ++x) {
        if (!m_sim.grid().in_bounds(x, y)) continue;
        Cell c = m_sim.grid().at(x, y);
        if (c.material == MATERIAL_NONE || (c.flags & FLAG_BODY)) continue;
        if (m_sim.materials()[c.material].type != CellType::Solid) continue;
        size_t k = (size_t)(y - y0) * w + (x - x0);
        pix[k] = c.material; var[k] = c.variant; hp[k] = c.hp; fl[k] = c.flags & FLAG_ON_FIRE;
        Cell empty; empty.variant = c.variant;
        m_sim.grid().set_cell(x, y, empty);
        ++count;
    }
    if (!count) return BODY_NONE;
    Vec2f com = compute_com(m_sim.materials(), pix, w, h, radius, count);
    return create({x0 + com.x, y0 + com.y}, 0.0f, w, h, pix, var, hp, fl, {0, 0}, 0.0f);
}

void PixelBodySystem::remove(BodyId id) {
    if (Body* b = find(id)) {
        erase(*b);
        b->dead = true;
        m_world->DestroyBody(b->b2);
        b->b2 = nullptr;
        m_bodies.erase(std::remove_if(m_bodies.begin(), m_bodies.end(), [](auto& p) { return p->dead; }), m_bodies.end());
    }
}

bool PixelBodySystem::info(BodyId id, PixelBodyInfo& out) const {
    const Body* b = find(id);
    if (!b) return false;
    const f32 ppm = m_cfg.pixels_per_meter;
    out.id = b->id;
    out.position = {b->b2->GetPosition().x * ppm, b->b2->GetPosition().y * ppm};
    out.angle = b->b2->GetAngle();
    out.velocity = {b->b2->GetLinearVelocity().x * ppm, b->b2->GetLinearVelocity().y * ppm};
    out.angular_velocity = b->b2->GetAngularVelocity();
    out.pixel_count = b->count;
    out.awake = b->b2->IsAwake();
    return true;
}

std::vector<PixelBodyInfo> PixelBodySystem::bodies() const {
    std::vector<PixelBodyInfo> v;
    for (auto& b : m_bodies) { PixelBodyInfo i; if (info(b->id, i)) v.push_back(i); }
    return v;
}

void PixelBodySystem::apply_impulse(BodyId id, Vec2f imp, Vec2f at) {
    if (Body* b = find(id)) {
        const f32 ppm = m_cfg.pixels_per_meter;
        b->b2->ApplyLinearImpulse(b2Vec2(imp.x / ppm, imp.y / ppm), b2Vec2(at.x / ppm, at.y / ppm), true);
    }
}

void PixelBodySystem::set_velocity(BodyId id, Vec2f v) {
    if (Body* b = find(id)) { b->b2->SetLinearVelocity(b2Vec2(v.x / m_cfg.pixels_per_meter, v.y / m_cfg.pixels_per_meter)); b->b2->SetAwake(true); }
}

// ---------------------------------------------------------------------------
// grid <-> body synchronisation
// ---------------------------------------------------------------------------
void PixelBodySystem::displace(i32 x, i32 y) {
    Grid& g = m_sim.grid();
    Cell occ = g.at(x, y);
    for (i32 rad = 1; rad <= 8; ++rad) {
        for (i32 oy = -rad; oy <= rad; ++oy) {
            for (i32 ox = -rad; ox <= rad; ++ox) {
                if (std::max(std::abs(ox), std::abs(oy)) != rad) continue;
                i32 nx = x + ox, ny = y + oy;
                if (!g.in_bounds(nx, ny) || g.at(nx, ny).material != MATERIAL_NONE) continue;
                occ.stamp = 0;
                g.set_cell(nx, ny, occ);
                return;
            }
        }
    }
    // nowhere to go: throw it out as a flying pixel so matter is not destroyed
    Particle p; p.pos = {x + 0.5f, y + 0.5f}; p.vel = {(m_sim.rng().unit() - 0.5f) * 4.0f, -2.0f - m_sim.rng().unit() * 2.0f};
    p.material = occ.material; p.on_fire = (occ.flags & FLAG_ON_FIRE) != 0; p.variant = occ.variant;
    m_sim.spawn_particle(p);
}

// Read state back out of the grid and (optionally) clear the cells. Pixels whose
// cells were destroyed meanwhile (acid, fire, explosion) are removed from the bitmap.
void PixelBodySystem::erase(Body& b) {
    Grid& g = m_sim.grid();
    bool changed = false;
    for (auto& [ci, pi] : b.drawn) {
        Cell& c = g.current_buffer()[(size_t)ci];
        const bool body_cell = (c.flags & FLAG_BODY) && c.body == (u16)b.id;
        const i32 x = ci % g.width(), y = ci / g.width();
        if (b.pix[(size_t)pi] == MATERIAL_NONE) {         // destroyed earlier (explosion / carve): clean up the leftover cell
            if (body_cell) { Cell empty; empty.variant = c.variant; g.set_cell(x, y, empty); }
            changed = true;
            continue;
        }
        if (!body_cell || c.material != b.pix[(size_t)pi]) {   // acid / fire / reaction took it
            b.pix[(size_t)pi] = MATERIAL_NONE;
            changed = true;
            continue;
        }
        b.hp[(size_t)pi] = c.hp;
        b.flags[(size_t)pi] = c.flags & FLAG_ON_FIRE;
        Cell empty; empty.variant = c.variant;
        g.set_cell(x, y, empty);
    }
    b.drawn.clear();
    b.is_drawn = false;
    if (changed) b.count = -1;   // marks "needs rebuild"
}

void PixelBodySystem::draw(Body& b) {
    Grid& g = m_sim.grid();
    const f32 ppm = m_cfg.pixels_per_meter;
    const f32 px = b.b2->GetPosition().x * ppm, py = b.b2->GetPosition().y * ppm;
    const f32 ang = b.b2->GetAngle();
    const f32 c = std::cos(ang), s = std::sin(ang);
    const f32 R = b.radius + 1.5f;
    b.drawn.clear();
    for (i32 y = (i32)std::floor(py - R); y <= (i32)std::ceil(py + R); ++y) {
        for (i32 x = (i32)std::floor(px - R); x <= (i32)std::ceil(px + R); ++x) {
            if (!g.in_bounds(x, y)) continue;
            f32 dx = (x + 0.5f) - px, dy = (y + 0.5f) - py;
            f32 lx = c * dx + s * dy + b.com.x;
            f32 ly = -s * dx + c * dy + b.com.y;
            i32 i = (i32)std::floor(lx), j = (i32)std::floor(ly);
            if (i < 0 || j < 0 || i >= b.w || j >= b.h) continue;
            size_t pi = (size_t)j * b.w + i;
            if (b.pix[pi] == MATERIAL_NONE) continue;
            Cell& t = g.at(x, y);
            if (t.material != MATERIAL_NONE) {
                if (t.flags & FLAG_BODY) continue;                                  // another body is here
                if (m_sim.materials()[t.material].type == CellType::Solid) continue; // static terrain wins
                displace(x, y);
            }
            Cell n;
            n.material = b.pix[pi];
            n.flags = (u8)(FLAG_BODY | b.flags[pi]);
            n.hp = b.hp[pi];
            n.body = (u16)b.id;
            n.variant = b.variant[pi] ? b.variant[pi] : 1;
            g.set_cell(x, y, n);
            b.drawn.emplace_back(g.index(x, y), (i32)pi);
        }
    }
    b.is_drawn = true;
}

// After pixels were destroyed: split into connected pieces, each its own body.
void PixelBodySystem::rebuild_or_split(Body& b) {
    const i32 w = b.w, h = b.h;
    std::vector<i32> comp((size_t)w * h, -1);
    struct Piece { std::vector<i32> px; i32 x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1; };
    std::vector<Piece> pieces;
    for (i32 j = 0; j < h; ++j) for (i32 i = 0; i < w; ++i) {
        size_t k = (size_t)j * w + i;
        if (b.pix[k] == MATERIAL_NONE || comp[k] >= 0) continue;
        Piece pc;
        std::vector<i32> stack{(i32)k};
        comp[k] = (i32)pieces.size();
        while (!stack.empty()) {
            i32 cur = stack.back(); stack.pop_back();
            pc.px.push_back(cur);
            i32 cx = cur % w, cy = cur / w;
            pc.x0 = std::min(pc.x0, cx); pc.x1 = std::max(pc.x1, cx);
            pc.y0 = std::min(pc.y0, cy); pc.y1 = std::max(pc.y1, cy);
            const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
            for (int d = 0; d < 4; ++d) {
                i32 nx = cx + dx[d], ny = cy + dy[d];
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                size_t nk = (size_t)ny * w + nx;
                if (b.pix[nk] == MATERIAL_NONE || comp[nk] >= 0) continue;
                comp[nk] = (i32)pieces.size();
                stack.push_back((i32)nk);
            }
        }
        pieces.push_back(std::move(pc));
    }

    const f32 ppm = m_cfg.pixels_per_meter;
    const Vec2f pos{b.b2->GetPosition().x * ppm, b.b2->GetPosition().y * ppm};
    const f32 ang = b.b2->GetAngle();
    const Vec2f v{b.b2->GetLinearVelocity().x * ppm, b.b2->GetLinearVelocity().y * ppm};
    const f32 om = b.b2->GetAngularVelocity();
    const f32 c = std::cos(ang), s = std::sin(ang);
    const Vec2f old_com = b.com;

    struct NewBody { Vec2f center; i32 w, h; std::vector<MaterialId> pix; std::vector<u8> var, fl; std::vector<u16> hp; Vec2f vel; };
    std::vector<NewBody> made;
    for (auto& pc : pieces) {
        if ((i32)pc.px.size() < m_cfg.min_fragment) continue;   // crumbles to nothing
        NewBody nb;
        nb.w = pc.x1 - pc.x0 + 1; nb.h = pc.y1 - pc.y0 + 1;
        nb.pix.assign((size_t)nb.w * nb.h, MATERIAL_NONE);
        nb.var.assign(nb.pix.size(), 0); nb.fl.assign(nb.pix.size(), 0); nb.hp.assign(nb.pix.size(), 0);
        for (i32 k : pc.px) {
            i32 x = k % w - pc.x0, y = k / w - pc.y0;
            size_t nk = (size_t)y * nb.w + x;
            nb.pix[nk] = b.pix[(size_t)k]; nb.var[nk] = b.variant[(size_t)k];
            nb.fl[nk] = b.flags[(size_t)k]; nb.hp[nk] = b.hp[(size_t)k];
        }
        f32 r; i32 cnt;
        Vec2f ncom = compute_com(m_sim.materials(), nb.pix, nb.w, nb.h, r, cnt);
        // the new centre of mass expressed in the old bitmap, then through the old transform
        Vec2f local{ncom.x + pc.x0 - old_com.x, ncom.y + pc.y0 - old_com.y};
        Vec2f rel{c * local.x - s * local.y, s * local.x + c * local.y};
        nb.center = pos + rel;
        nb.vel = {v.x - om * rel.y, v.y + om * rel.x};
        made.push_back(std::move(nb));
    }
    // remove the old body, then create the pieces
    m_world->DestroyBody(b.b2);
    b.b2 = nullptr;
    b.dead = true;
    for (auto& nb : made) {
        create(nb.center, ang, nb.w, nb.h, std::move(nb.pix), std::move(nb.var), std::move(nb.hp), std::move(nb.fl), nb.vel, om);
    }
}

// ---------------------------------------------------------------------------
// static terrain collision, built lazily around awake bodies
// ---------------------------------------------------------------------------
void PixelBodySystem::update_terrain() {
    const f32 ppm = m_cfg.pixels_per_meter;
    const i32 B = m_cfg.terrain_block;
    std::vector<i64> needed;
    auto key = [](i32 bx, i32 by) { return ((i64)bx << 32) ^ (i64)(u32)by; };
    for (auto& b : m_bodies) {
        if (b->dead || !b->b2) continue;
        // sleeping bodies keep their collision too: destroying it would wake them again
        f32 cx = b->b2->GetPosition().x * ppm, cy = b->b2->GetPosition().y * ppm;
        f32 R = b->radius + (f32)m_cfg.terrain_margin;
        for (i32 by = (i32)std::floor((cy - R) / B); by <= (i32)std::floor((cy + R) / B); ++by)
            for (i32 bx = (i32)std::floor((cx - R) / B); bx <= (i32)std::floor((cx + R) / B); ++bx) {
                if (bx < -1 || by < -1 || bx > m_sim.grid().width() / B + 1 || by > m_sim.grid().height() / B + 1) continue;
                needed.push_back(key(bx, by));
            }
    }
    std::sort(needed.begin(), needed.end());
    needed.erase(std::unique(needed.begin(), needed.end()), needed.end());

    for (auto it = m_terrain.begin(); it != m_terrain.end();) {
        if (!std::binary_search(needed.begin(), needed.end(), it->first)) {
            m_world->DestroyBody(it->second->b2);
            it = m_terrain.erase(it);
        } else ++it;
    }

    const Grid& g = m_sim.grid();
    const i32 S = B + 2;   // one pixel of overlap on every side hides block seams
    std::vector<u8> mask((size_t)S * S);
    for (i64 k : needed) {
        i32 bx = (i32)(k >> 32), by = (i32)(u32)(k & 0xFFFFFFFF);
        const i32 ox = bx * B - 1, oy = by * B - 1;
        u64 h = 1469598103934665603ull;
        for (i32 j = 0; j < S; ++j) for (i32 i = 0; i < S; ++i) {
            i32 x = ox + i, y = oy + j;
            bool solid;
            if (!g.in_bounds(x, y)) solid = true;
            else {
                const Cell& c = g.at(x, y);
                solid = c.material != MATERIAL_NONE && !(c.flags & FLAG_BODY) && m_sim.materials()[c.material].type == CellType::Solid;
            }
            mask[(size_t)j * S + i] = solid;
            h = (h ^ (u64)solid) * 1099511628211ull;
        }
        auto it = m_terrain.find(k);
        if (it != m_terrain.end() && it->second->hash == h) continue;
        Terrain* t;
        if (it == m_terrain.end()) {
            auto nt = std::make_unique<Terrain>();
            b2BodyDef bd; bd.type = b2_staticBody; bd.position.Set(ox / ppm, oy / ppm);
            nt->b2 = m_world->CreateBody(&bd);
            t = nt.get();
            m_terrain[k] = std::move(nt);
        } else {
            t = it->second.get();
            while (b2Fixture* f = t->b2->GetFixtureList()) t->b2->DestroyFixture(f);
        }
        t->hash = h;
        ++m_terrain_rebuilds;
        for (const Tri& tri : triangulate_mask(mask, S, S)) {
            b2Vec2 v[3];
            for (int q = 0; q < 3; ++q) v[q].Set(tri.x[q] / ppm, tri.y[q] / ppm);
            f32 area = std::fabs((v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y)) * 0.5f;
            if (area < 0.0004f) continue;
            f32 fr = 0.6f;
            i32 cx = ox + (i32)std::floor((tri.x[0] + tri.x[1] + tri.x[2]) / 3.0f);
            i32 cy = oy + (i32)std::floor((tri.y[0] + tri.y[1] + tri.y[2]) / 3.0f);
            if (g.in_bounds(cx, cy) && g.at(cx, cy).material != MATERIAL_NONE) fr = m_sim.materials()[g.at(cx, cy).material].solid_friction;
            b2PolygonShape shape; shape.Set(v, 3);
            if (shape.m_count < 3) continue;
            b2FixtureDef fd; fd.shape = &shape; fd.friction = fr; fd.restitution = 0.15f; fd.restitutionThreshold = 8.0f;
            t->b2->CreateFixture(&fd);
        }
    }
}


// ---------------------------------------------------------------------------
// buoyancy and drag
// ---------------------------------------------------------------------------
// A body pixel counts as submerged when liquid touches it (looking out through the
// body's own pixels in four directions): liquid on at least two sides, or liquid
// directly above. Each submerged pixel gets Archimedes' upward force from the
// liquid's density, so wood floats, rock sinks, and oil/lava/water differ.
void PixelBodySystem::apply_fluids(Body& b) {
    if (!b.is_drawn || b.drawn.empty()) return;
    const Grid& g = m_sim.grid();
    const f32 ppm = m_cfg.pixels_per_meter;
    auto probe = [&](i32 x, i32 y, i32 dx, i32 dy) -> const Cell* {
        for (int k = 1; k <= 48; ++k) {
            i32 nx = x + dx * k, ny = y + dy * k;
            if (!g.in_bounds(nx, ny)) return nullptr;
            const Cell& c = g.at(nx, ny);
            if ((c.flags & FLAG_BODY) && c.body == (u16)b.id) continue;
            return &c;
        }
        return nullptr;
    };
    auto liquid_density = [&](const Cell* c) -> f32 {
        if (!c || c->material == MATERIAL_NONE || (c->flags & FLAG_BODY)) return 0.0f;
        const MaterialProps& p = m_sim.materials()[c->material];
        return p.type == CellType::Liquid ? p.density : 0.0f;
    };
    f64 fy = 0, cx = 0, cy = 0; i32 wet = 0;
    const f32 area_m2 = 1.0f / (ppm * ppm);
    const f32 gmeters = m_cfg.gravity_px / ppm;
    for (auto& [ci, pi] : b.drawn) {
        (void)pi;
        i32 x = ci % g.width(), y = ci / g.width();
        const Cell* cu = probe(x, y, 0, -1);
        const Cell* cd = probe(x, y, 0, 1);
        const Cell* cl = probe(x, y, -1, 0);
        const Cell* cr = probe(x, y, 1, 0);
        f32 up = liquid_density(cu), dn = liquid_density(cd), lf = liquid_density(cl), rt = liquid_density(cr);
        // a side that is solid (pool wall, terrain) is "closed": liquid on the other side still wets us
        auto closed = [&](const Cell* c) { return c && c->material != MATERIAL_NONE && m_sim.materials()[c->material].type != CellType::Liquid &&
                                                 m_sim.materials()[c->material].type != CellType::Gas; };
        bool wet_px = up > 0 || (lf > 0 && rt > 0) || (lf > 0 && closed(cr)) || (rt > 0 && closed(cl));
        if (!wet_px) continue;
        f32 rho = std::max({up, dn, lf, rt}) * m_cfg.liquid_density_scale;
        fy -= rho * gmeters * area_m2;
        cx += x + 0.5; cy += y + 0.5;
        ++wet;
    }
    f32 frac = (f32)wet / (f32)std::max<size_t>(1, b.drawn.size());
    b.b2->SetLinearDamping(0.02f + frac * 2.5f);
    b.b2->SetAngularDamping(0.05f + frac * 2.5f);
    if (wet > 0) {
        b.b2->ApplyForce(b2Vec2(0.0f, (f32)fy), b2Vec2((f32)(cx / wet) / ppm, (f32)(cy / wet) / ppm), true);
    }
}

// ---------------------------------------------------------------------------
// frame step
// ---------------------------------------------------------------------------
void PixelBodySystem::step() {
    // 0. fluids push on bodies (needs the bodies still stamped in the grid)
    for (auto& b : m_bodies) if (!b->dead && b->b2 && b->b2->IsAwake()) apply_fluids(*b);

    // 1. read back / lift awake bodies out of the grid
    std::vector<BodyId> ids;
    for (auto& b : m_bodies) ids.push_back(b->id);
    for (BodyId id : ids) {
        Body* b = find(id);
        if (!b) continue;
        bool awake = b->b2->IsAwake() || !b->is_drawn;
        // sleeping bodies stay in the grid; they only get verified (cheap) so acid / fire damage is noticed
        bool dirty = false;
        if (awake) { erase(*b); dirty = b->count < 0; }
        else {
            for (auto& [ci, pi] : b->drawn) {
                const Cell& c = m_sim.grid().current_buffer()[(size_t)ci];
                bool ours = (c.flags & FLAG_BODY) && c.body == (u16)b->id && c.material == b->pix[(size_t)pi] && b->pix[(size_t)pi] != MATERIAL_NONE;
                if (!ours) { dirty = true; break; }
            }
            if (dirty) { erase(*b); b->count = -1; }
        }
        if (dirty) rebuild_or_split(*b);
    }
    m_bodies.erase(std::remove_if(m_bodies.begin(), m_bodies.end(), [](auto& p) { return p->dead; }), m_bodies.end());

    // 2. collision geometry for the area around awake bodies, then physics
    update_terrain();
    m_world->Step(TICK_DT, 8, 3);

    // 3. stamp bodies back into the grid
    for (auto& b : m_bodies) {
        if (!b->is_drawn) draw(*b);
        if (b->count < 0) {   // recount after damage
            f32 r; i32 cnt;
            compute_com(m_sim.materials(), b->pix, b->w, b->h, r, cnt);
            b->count = cnt;
        }
    }
}

// ---------------------------------------------------------------------------
// damage
// ---------------------------------------------------------------------------
i32 PixelBodySystem::carve(Vec2f center, f32 radius) {
    const f32 ppm = m_cfg.pixels_per_meter;
    i32 removed = 0;
    std::vector<BodyId> ids;
    for (auto& b : m_bodies) ids.push_back(b->id);
    for (BodyId id : ids) {
        Body* b = find(id);
        if (!b) continue;
        const f32 px = b->b2->GetPosition().x * ppm, py = b->b2->GetPosition().y * ppm;
        const f32 ang = b->b2->GetAngle(), c = std::cos(ang), s = std::sin(ang);
        if (std::hypot(center.x - px, center.y - py) > radius + b->radius + 1) continue;
        i32 here = 0;
        // erase first so the bitmap holds the live state, then cut
        erase(*b);
        for (i32 j = 0; j < b->h; ++j) for (i32 i = 0; i < b->w; ++i) {
            size_t k = (size_t)j * b->w + i;
            if (b->pix[k] == MATERIAL_NONE) continue;
            f32 lx = i + 0.5f - b->com.x, ly = j + 0.5f - b->com.y;
            f32 wx = px + c * lx - s * ly, wy = py + s * lx + c * ly;
            if (std::hypot(wx - center.x, wy - center.y) <= radius) { b->pix[k] = MATERIAL_NONE; ++here; }
        }
        removed += here;
        if (here > 0) { b->b2->SetAwake(true); rebuild_or_split(*b); }
    }
    m_bodies.erase(std::remove_if(m_bodies.begin(), m_bodies.end(), [](auto& p) { return p->dead; }), m_bodies.end());
    return removed;
}

void PixelBodySystem::on_explosion(const ExplosionDesc& d) {
    if (!d.push_bodies) return;
    const f32 ppm = m_cfg.pixels_per_meter;
    for (auto& b : m_bodies) {
        if (b->dead || !b->b2) continue;
        const f32 px = b->b2->GetPosition().x * ppm, py = b->b2->GetPosition().y * ppm;
        const f32 dist_c = std::hypot(px - d.center.x, py - d.center.y);
        if (dist_c > d.radius * 1.8f + b->radius) continue;
        const f32 ang = b->b2->GetAngle(), c = std::cos(ang), s = std::sin(ang);
        // break pixels the blast is strong enough for
        bool any = false;
        f32 nearest = 1e9f; Vec2f nearest_pt{px, py};
        for (i32 j = 0; j < b->h; ++j) for (i32 i = 0; i < b->w; ++i) {
            size_t k = (size_t)j * b->w + i;
            if (b->pix[k] == MATERIAL_NONE) continue;
            f32 lx = i + 0.5f - b->com.x, ly = j + 0.5f - b->com.y;
            Vec2f w{px + c * lx - s * ly, py + s * lx + c * ly};
            f32 dist = std::hypot(w.x - d.center.x, w.y - d.center.y);
            if (dist < nearest) { nearest = dist; nearest_pt = w; }
            if (dist > d.radius) continue;
            f32 eff = d.power * (1.0f - 0.35f * dist / (f32)d.radius);
            if ((f32)m_sim.materials()[b->pix[k]].durability <= eff) { b->pix[k] = MATERIAL_NONE; any = true; }
        }
        // shove it: a velocity change that falls off with distance
        if (nearest < d.radius * 1.8f) {
            f32 fall = std::max(0.0f, 1.0f - nearest / (d.radius * 1.8f));
            Vec2f dir{px - d.center.x, py - d.center.y};
            f32 l = std::hypot(dir.x, dir.y);
            dir = l > 0.01f ? dir / l : Vec2f{0, -1};
            f32 dv = 38.0f * d.power * fall;                     // px/s
            f32 mass = b->b2->GetMass();
            b->b2->ApplyLinearImpulse(b2Vec2(dir.x * dv / ppm * mass, (dir.y * dv - 30.0f * fall) / ppm * mass),
                                      b2Vec2(nearest_pt.x / ppm, nearest_pt.y / ppm), true);
        }
        (void)any;   // destroyed pixels are noticed and split off in step()
    }
}

} // namespace vampphysics
