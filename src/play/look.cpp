#include "vampphysics/play/play.h"
#include <cmath>
#include <cstring>

namespace vampphysics::play {

// ----------------------------------------------------------------- palettes ----
static const Color CLOTH[] = {
    {196, 52, 48}, {222, 120, 44}, {232, 190, 60}, {70, 120, 200}, {120, 60, 170}, {46, 140, 96},
    {200, 80, 150}, {70, 70, 84}, {232, 232, 236}, {146, 100, 60}, {40, 170, 190}, {24, 24, 36},
    {96, 60, 40}, {150, 190, 60}, {170, 170, 190}, {240, 150, 150}};
static const Color SKIN[] = {{246, 214, 180}, {228, 176, 132}, {190, 130, 92}, {132, 86, 58}, {96, 62, 44}, {150, 200, 140}, {170, 190, 220}, {210, 210, 200}};
static const Color HAIR[] = {{30, 24, 24}, {88, 58, 38}, {170, 170, 176}, {232, 214, 150}, {190, 70, 40}, {236, 236, 240}, {60, 90, 180}, {120, 50, 150}, {60, 150, 90}, {220, 110, 170}};
static const Color MAGIC[] = {{255, 170, 70}, {90, 190, 255}, {150, 255, 110}, {255, 90, 150}, {190, 130, 255}, {255, 240, 120}, {120, 255, 230}, {255, 90, 60}, {235, 235, 255}, {255, 140, 255}};

Color PlayerLook::cloth(int i) { return CLOTH[((i % 16) + 16) % 16]; }
int PlayerLook::cloth_count() { return 16; }
Color PlayerLook::skin_c(int i) { return SKIN[((i % 8) + 8) % 8]; }
int PlayerLook::skin_count() { return 8; }
Color PlayerLook::hair_c(int i) { return HAIR[((i % 10) + 10) % 10]; }
int PlayerLook::hair_count() { return 10; }
Color PlayerLook::magic_c(int i) { return MAGIC[((i % 10) + 10) % 10]; }
int PlayerLook::magic_count() { return 10; }

void PlayerLook::randomize(Rng& r) {
    hat = r.range(0, HATS - 1); hat_col = r.range(0, 15); robe = r.range(0, 15); trim = r.range(0, 15);
    skin = r.range(0, 7); hair = r.range(0, 9); beard = r.range(0, BEARDS - 1); boots = r.range(0, 15);
    magic = r.range(0, 9); robe_style = r.range(0, ROBE_STYLES - 1);
}

static Color mul(Color c, float k) {
    return Color{(u8)std::min(255.f, c.r * k), (u8)std::min(255.f, c.g * k), (u8)std::min(255.f, c.b * k)};
}
static Color mix(Color a, Color b, float t) {
    return Color{(u8)(a.r + (b.r - a.r) * t), (u8)(a.g + (b.g - a.g) * t), (u8)(a.b + (b.b - a.b) * t)};
}

// ------------------------------------------------------------------- wizard ----
// Coordinates inside the sprite: column c in [-4..3] is mirrored about x=-0.5 when
// facing left; row r counts upwards from the soles (r = 0 is the bottom row).
Vec2f draw_wizard(Canvas& cv, int fx, int fy, const PlayerLook& L, const Pose& P) {
    const Color robe = PlayerLook::cloth(L.robe), trim = PlayerLook::cloth(L.trim);
    const Color hatc = PlayerLook::cloth(L.hat_col), boots = PlayerLook::cloth(L.boots);
    const Color skin = PlayerLook::skin_c(L.skin), hair = PlayerLook::hair_c(L.hair), magic = PlayerLook::magic_c(L.magic);
    const int f = P.facing >= 0 ? 1 : -1;

    float bob = 0;
    if (P.moving) bob = std::fabs(std::sin(P.walk)) > 0.7f ? 1.f : 0.f;
    int lift = (int)bob;
    if (P.levitating) lift = 2;

    auto px = [&](int c, int r, Color col) {
        if (P.hurt > 0) col = mix(col, Color{255, 255, 255}, std::min(1.f, P.hurt));
        else if (P.burning) col = mix(col, Color{255, 150, 40}, 0.35f);
        int x = fx + (f > 0 ? c : -1 - c);
        int y = fy - 1 - r - (r >= 2 ? lift : 0);   // upper body bobs, boots stay planted
        cv.put(x, y, col);
    };
    auto row = [&](int c0, int c1, int r, Color col) { for (int c = c0; c <= c1; ++c) px(c, r, col); };

    // ---- boots / legs
    bool leftUp = P.moving && std::sin(P.walk) > 0.3f, rightUp = P.moving && std::sin(P.walk) < -0.3f;
    if (P.levitating) { leftUp = true; rightUp = false; }
    for (int r = 0; r < 2; ++r) {
        if (!(leftUp && r == 0)) row(-2, -1, r, mul(boots, r == 0 ? 0.7f : 1.f));
        if (!(rightUp && r == 0)) row(0, 1, r, mul(boots, r == 0 ? 0.7f : 1.f));
    }
    if (P.levitating) { row(-2, -1, 1, mul(boots, 0.9f)); }

    // ---- robe (hem flutters while levitating / moving)
    for (int r = 2; r <= 4; ++r) {
        int c0 = -3, c1 = 2;
        if (P.levitating && r == 2) { c0 = -3 + ((int)(P.time * 12) & 1); c1 = 2 - ((int)(P.time * 12 + 1) & 1); }
        row(c0, c1, r, robe);
    }
    row(-3, 2, 2, trim);
    for (int r = 5; r <= 8; ++r) row(-2, 1, r, robe);
    row(-2, 1, 5, trim);                       // belt
    px(0, 5, mul(Color{250, 220, 120}, 1.f));  // buckle
    // robe styles
    if (L.robe_style == 1) { for (int r = 3; r <= 8; r += 2) row(r <= 4 ? -3 : -2, r <= 4 ? 2 : 1, r, mix(robe, trim, 0.55f)); }
    if (L.robe_style == 2) {
        int t = (int)(P.time * 4);
        const int sx[5] = {-2, 1, -1, 0, 2}; const int sr[5] = {3, 4, 7, 8, 3};
        for (int i = 0; i < 5; ++i) if (((t + i) & 3) != 0) px(sx[i], sr[i], mix(magic, Color{255, 255, 255}, 0.4f));
    }
    // shading: darker back column
    for (int r = 3; r <= 8; ++r) { Color c0 = mul(robe, 0.72f); px(r <= 4 ? -3 : -2, r, c0); }

    // ---- head
    row(-2, 1, 9, skin); row(-2, 1, 10, skin); row(-2, 1, 11, skin); row(-2, 1, 12, skin);
    if (L.hat == 1) {   // hood leaves only a face opening
        row(-3, 2, 9, hatc); row(-3, 2, 13, hatc); for (int r = 10; r <= 12; ++r) { px(-3, r, hatc); px(-2, r, mul(hatc, 0.8f)); px(2, r, hatc); }
        row(0, 1, 9, mul(skin, 0.9f));
    }
    px(1, 11, Color{20, 18, 28}); px(-1, 11, Color{20, 18, 28});          // eyes
    px(0, 10, mul(skin, 0.86f));                                          // nose shade
    if (P.hurt > 0.3f) px(0, 9, Color{120, 20, 20});

    // hair (back + sides) unless a hood covers it
    if (L.hat != 1) { for (int r = 10; r <= 12; ++r) px(-2, r, hair); if (L.hat == 5 || L.hat == 2) row(-2, 1, 12, hair); }
    // beard
    if (L.beard == 1) { row(-1, 1, 9, hair); }
    if (L.beard == 2) { row(-1, 1, 9, hair); row(-1, 0, 8, hair); row(-1, 0, 7, hair); px(0, 6, hair); }
    if (L.beard == 3) { row(-1, 1, 9, hair); px(0, 8, hair); px(0, 7, mul(hair, 0.8f)); px(0, 6, trim); }

    // ---- hats
    switch (L.hat) {
        case 0: {   // classic pointed wizard hat, tip leans back
            row(-3, 2, 13, hatc); row(-3, 2, 13, hatc); row(-2, 1, 14, trim); row(-2, 1, 15, hatc);
            row(-1, 0, 16, hatc); px(-1, 17, hatc); px(-2, 18, mul(hatc, 0.85f)); px(-3, 18, mul(hatc, 0.7f));
            px(-1, 15, mul(hatc, 0.75f)); break; }
        case 2: row(-2, 1, 13, hatc); row(-1, 0, 14, hatc); px(0, 14, mul(hatc, 1.2f)); px(-2, 13, mul(hatc, 0.8f)); break;
        case 3: { Color g{240, 200, 70}; row(-2, 1, 13, g); px(-2, 14, g); px(0, 14, g); px(1, 14, g); px(0, 15, g); px(-2, 15, g);
                  px(-1, 13, Color{200, 40, 50}); break; }
        case 4: { Color h{150, 150, 164}; row(-2, 1, 13, h); row(-2, 1, 12, h); px(-1, 11, mul(h, 0.7f)); px(-3, 13, Color{236, 226, 196}); px(-3, 14, Color{236, 226, 196}); px(-3, 15, Color{236, 226, 196});
                  px(2, 13, Color{236, 226, 196}); px(2, 14, Color{236, 226, 196}); px(2, 15, Color{236, 226, 196}); px(-4, 15, Color{236, 226, 196}); px(3, 15, Color{236, 226, 196}); break; }
        case 5: { row(-2, 1, 13, hair); px(-1, 14, hair); px(1, 14, hair); px(0, 14, mul(hair, 1.1f)); row(-2, 1, 12, trim); break; }
        case 6: { row(-4, 3, 13, hatc); row(-2, 1, 14, hatc); row(-2, 1, 15, hatc); row(-1, 0, 16, mul(hatc, 0.9f)); row(-2, 1, 14, trim);
                  px(-4, 13, mul(hatc, 0.75f)); px(3, 13, mul(hatc, 0.75f)); break; }
        default: break;
    }

    // ---- casting arm + wand
    float ax = P.aim_x * (float)f, ay = P.aim_y;           // in mirrored sprite space aim.x is flipped so +x = forward
    float alen = std::sqrt(ax * ax + ay * ay); if (alen < 0.001f) { ax = 1; ay = 0; alen = 1; }
    ax /= alen; ay /= alen;
    // clamp so the wizard does not break his arm behind his back
    if (ax < 0.15f) { ax = 0.15f; float l = std::sqrt(ax * ax + ay * ay); ax /= l; ay /= l; }
    int shoulder_c = 1, shoulder_r = 8;
    // screen y grows downwards, rows grow upwards: aiming down (aim_y > 0) lowers the row
    float hx = shoulder_c + ax * 2.f, hy = shoulder_r - ay * 2.f;
    px(shoulder_c, shoulder_r, robe); px((int)std::round(shoulder_c + ax), (int)std::round(shoulder_r - ay), robe); px((int)std::round(hx), (int)std::round(hy), skin);
    int hc = (int)std::round(hx), hr = (int)std::round(hy);
    float tipc = (float)hc, tipr = (float)hr;
    const int wl = 8;
    for (int i = 1; i <= wl; ++i) {
        tipc = hc + ax * i; tipr = hr - ay * i;
        Color wc = i >= wl - 1 ? mix(magic, Color{255, 255, 255}, 0.5f) : (i < 3 ? Color{150, 100, 60} : Color{176, 126, 78});
        px((int)std::round(tipc), (int)std::round(tipr), wc);
    }
    // tip position in canvas space
    int tc = (int)std::round(tipc), tr = (int)std::round(tipr);
    int tx = fx + (f > 0 ? tc : -1 - tc);
    int ty = fy - 1 - tr - (tr >= 2 ? lift : 0);
    return Vec2f{(float)tx + 0.5f, (float)ty + 0.5f};
}

} // namespace vampphysics::play
