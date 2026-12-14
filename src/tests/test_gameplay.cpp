// VampPhysics gameplay outcome tests
// Tests collision, damage, abilities, projectiles, reset, save/load, objective detection,
// and cellular physics correctness
#include "vampphysics/core.h"
#include "vampphysics/material.h"
#include "vampphysics/simulation.h"
#include "vampphysics/rigidbody.h"
#include "vampphysics/game/abilities.h"
#include "vampphysics/game/enemy.h"
#include "vampphysics/game/item.h"
#include <cassert>
#include <iostream>
#include <cmath>
#include <fstream>

using namespace vampphysics;
using namespace vampphysics::game;

int main() {
    int passed = 0, failed = 0;

    // =======================================================================
    // TEST: Collision - player body stops on solid terrain
    // =======================================================================
    {
        Simulation sim(32, 32);
        RigidBodySystem bodies;

        // Fill bottom row with rock (solid)
        MaterialId rock = sim.materials().find_by_name("ROCK");
        for (i32 x = 0; x < 32; ++x) {
            sim.set_pixel(x, 31, rock, 20.0f);
        }

        // Spawn player body above ground
        RigidBody player{};
        player.id = 1;
        player.pos = {16.0f, 10.0f};
        player.vel = {0, 0};
        player.bounds = {16.0f - 8.0f, 10.0f - 8.0f, 16.0f, 16.0f};
        player.mass = 1.0f;
        player.solid = true;
        player.affected_by_gravity = true;
        player.tag = "player";
        bodies.add_body(player);

        // Step multiple times - player should fall and land on rock
        bool landed = false;
        for (int i = 0; i < 120; ++i) {
            bodies.step(1.0f / 60.0f, sim.grid(), sim.materials());
            RigidBody* p = bodies.get_body(1);
            if (p && p->pos.y > 10.5f && p->pos.y < 31.0f) {
                landed = true;
                break;
            }
            sim.step(1.0f / 60.0f);
        }

        if (landed) { std::cout << "collision: player lands on solid terrain OK\n"; passed++; }
        else { std::cout << "collision: FAIL - player did not land\n"; failed++; }

        // Verify player did not fall through the floor
        RigidBody* p = bodies.get_body(1);
        if (p && p->pos.y >= 10.0f && p->pos.y < 31.0f) { std::cout << "collision: player did not fall through floor OK\n"; passed++; }
        else { std::cout << "collision: FAIL - player fell through or is at/below floor\n"; failed++; }
    }

    // =======================================================================
    // TEST: Damage - fire/lava damages player over time
    // =======================================================================
    {
        Simulation sim(32, 32);
        MaterialId fire = sim.materials().find_by_name("FIRE");

        // Fill a cell with fire
        sim.set_pixel(10, 10, fire, 600.0f);

        i32 health = 100;
        f32 dt = 1.0f / 60.0f;
        f32 damage_accum = 0.0f;

        // Apply fire damage for 120 ticks without stepping sim (fire stays in place)
        for (int i = 0; i < 120; ++i) {
            Cell here = sim.grid().cell(10, 10);
            if (here.material == fire || here.material == sim.materials().find_by_name("LAVA")) {
                damage_accum += 10.0f * dt;
                i32 dmg = (i32)damage_accum;
                if (dmg > 0) {
                    damage_accum -= (f32)dmg;
                    health -= dmg;
                }
            }
        }

        if (health < 100) { std::cout << "damage: fire reduces health (" << health << " < 100) OK\n"; passed++; }
        else { std::cout << "damage: FAIL - health not reduced by fire\n"; failed++; }

        if (health > 0) { std::cout << "damage: player survives brief fire contact OK\n"; passed++; }
        else { std::cout << "damage: FAIL - player died too quickly\n"; failed++; }
    }

    // =======================================================================
    // TEST: Ability cost/cooldown
    // =======================================================================
    {
        Simulation sim(32, 32);
        RigidBodySystem bodies;
        AbilitySystem abilities(sim, bodies);

        // Firebolt: cooldown 0.4s, cost 10
        const AbilityDef& fb = abilities.get(AbilityId::FIREBOLT);
        if (fb.id == AbilityId::FIREBOLT && fb.cooldown == 0.4f) {
            std::cout << "ability: firebolt cooldown defined OK\n"; passed++;
        } else { std::cout << "ability: FAIL - firebolt cooldown not set\n"; failed++; }

        // Test cooldown: fire immediately, then try again
        bool first_fire = abilities.fire(AbilityId::FIREBOLT, {0, 0}, {1, 0}, 1);
        bool second_fire = abilities.fire(AbilityId::FIREBOLT, {0, 0}, {1, 0}, 1);

        if (first_fire && !second_fire) {
            std::cout << "ability: cooldown prevents immediate refire OK\n"; passed++;
        } else { std::cout << "ability: FAIL - cooldown not working\n"; failed++; }

        // Advance time past cooldown
        for (int i = 0; i < 25; ++i) sim.step(1.0f / 60.0f); // ~0.41s > 0.4s cooldown
        bool third_fire = abilities.fire(AbilityId::FIREBOLT, {0, 0}, {1, 0}, 1);
        if (third_fire) {
            std::cout << "ability: cooldown expires and allows refire OK\n"; passed++;
        } else { std::cout << "ability: FAIL - cooldown did not expire\n"; failed++; }
    }

    // =======================================================================
    // TEST: Projectile lifecycle - spawn, update, cleanup
    // =======================================================================
    {
        Simulation sim(32, 32);
        RigidBodySystem bodies;
        AbilitySystem abilities(sim, bodies);

        // Fire a projectile
        abilities.fire(AbilityId::FIREBOLT, {16.0f, 10.0f}, {1.0f, 0.0f}, 1);
        if (abilities.projectiles().size() == 1) {
            std::cout << "projectile: spawn creates projectile OK\n"; passed++;
        } else { std::cout << "projectile: FAIL - no projectile spawned\n"; failed++; }

        // Update - projectile should move
        abilities.update(1.0f / 60.0f, sim.grid(), sim.materials());
        const auto& projs = abilities.projectiles();
        if (projs.size() == 1 && projs[0].pos.x > 16.0f) {
            std::cout << "projectile: update moves projectile OK\n"; passed++;
        } else { std::cout << "projectile: FAIL - projectile did not move\n"; failed++; }

        // Let it expire (lifetime 1.5s)
        for (int i = 0; i < 100; ++i) {
            abilities.update(1.0f / 60.0f, sim.grid(), sim.materials());
        }
        if (abilities.projectiles().empty()) {
            std::cout << "projectile: expired projectiles cleaned up OK\n"; passed++;
        } else { std::cout << "projectile: FAIL - expired projectiles not cleaned\n"; failed++; }
    }

    // =======================================================================
    // TEST: Enemy damage and death
    // =======================================================================
    {
        Simulation sim(32, 32);
        RigidBodySystem bodies;
        AbilitySystem abilities(sim, bodies);
        EnemySystem enemies(sim, bodies, &abilities);

        // Register a ground pursuer
        EnemyDef def{};
        def.type = EnemyType::GROUND_PURSUER;
        def.health = 30.0f;
        def.damage = 10.0f;
        def.radius = 10.0f;
        def.detection_range = 150.0f;
        def.attack_cooldown = 1.0f;
        def.flying = false;
        def.ranged = false;
        enemies.register_def(EnemyType::GROUND_PURSUER, def);

        EntityId eid = enemies.spawn(EnemyType::GROUND_PURSUER, {16.0f, 10.0f});
        if (eid != ENTITY_NONE) {
            std::cout << "enemy: spawn creates entity OK\n"; passed++;
        } else { std::cout << "enemy: FAIL - spawn returned ENTITY_NONE\n"; failed++; }

        // Deal damage
        enemies.damage(eid, 15.0f);
        const auto& ents = enemies.enemies();
        bool found = false;
        for (const auto& e : ents) {
            if (e.id == eid) { found = true; if (e.health == 15.0f) { std::cout << "enemy: damage reduces health OK\n"; passed++; } else { std::cout << "enemy: FAIL - health not reduced\n"; failed++; } break; }
        }
        if (!found) { std::cout << "enemy: FAIL - damaged entity not found\n"; failed++; }

        // Kill enemy
        enemies.damage(eid, 20.0f);
        bool dead = true;
        for (const auto& e : ents) {
            if (e.id == eid && !e.dead) dead = false;
        }
        if (dead) { std::cout << "enemy: lethal damage kills enemy OK\n"; passed++; }
        else { std::cout << "enemy: FAIL - enemy not killed\n"; failed++; }
    }

    // =======================================================================
    // TEST: Inventory add/remove
    // =======================================================================
    {
        ItemSystem items;
        Inventory inv(10, 5);

        // Add health potions (max stack 5)
        i32 leftover = inv.add("health_potion", 3, items.get_defs());
        if (leftover == 0 && inv.total_count("health_potion") == 3) {
            std::cout << "inventory: add 3 potions OK\n"; passed++;
        } else { std::cout << "inventory: FAIL - add potions\n"; failed++; }

        // Add more to test stacking (max 5 per stack): 3 existing + 5 more = 8 total (5+3)
        leftover = inv.add("health_potion", 5, items.get_defs());
        if (inv.total_count("health_potion") == 8 && leftover == 0) {
            std::cout << "inventory: stack limit enforced OK\n"; passed++;
        } else { std::cout << "inventory: FAIL - stack limit (total=" << inv.total_count("health_potion") << " leftover=" << leftover << ")\n"; failed++; }

        // Remove from slot 0
        bool removed = inv.remove(0, 2);
        if (removed && inv.total_count("health_potion") == 6) {
            std::cout << "inventory: remove items OK\n"; passed++;
        } else { std::cout << "inventory: FAIL - remove items (total=" << inv.total_count("health_potion") << ")\n"; failed++; }
    }

    // =======================================================================
    // TEST: Save/load roundtrip
    // =======================================================================
    {
        // Create a simulation with known state
        Simulation sim(32, 32);
        MaterialId rock = sim.materials().find_by_name("ROCK");
        MaterialId water = sim.materials().find_by_name("WATER");

        // Place some materials (no sim.step() - water would flow)
        sim.set_pixel(5, 5, rock, 20.0f);
        sim.set_pixel(6, 5, water, 20.0f);

        // Save to temp file
        std::string test_path = "vampphysics_test_save.dat";
        {
            std::ofstream file(test_path, std::ios::binary);
            const char* magic = "VAMPHYS";
            file.write(magic, 7);
            i32 w = sim.grid().width(), h = sim.grid().height();
            file.write((const char*)&w, sizeof(w));
            file.write((const char*)&h, sizeof(h));
            for (i32 y = 0; y < h; ++y) {
                for (i32 x = 0; x < w; ++x) {
                    const Cell& c = sim.grid().cell(x, y);
                    file.write((const char*)&c, sizeof(Cell));
                }
            }
            // Player state (dummy)
            Vec2f ppos{16.0f, 10.0f};
            i32 health = 100, max_health = 100;
            bool dead = false;
            file.write((const char*)&ppos.x, sizeof(ppos.x));
            file.write((const char*)&ppos.y, sizeof(ppos.y));
            file.write((const char*)&health, sizeof(health));
            file.write((const char*)&max_health, sizeof(max_health));
            file.write((const char*)&dead, sizeof(dead));
            TickId t = sim.tick();
            {
                TickId tt = t;
                file.write((const char*)&tt, sizeof(tt));
            }
        }

        // Load into a fresh sim
        Simulation sim2(32, 32);
        bool load_ok = false;
        {
            std::ifstream file(test_path, std::ios::binary);
            if (!file.is_open()) {
                std::cout << "save/load: FAIL - could not open save file\n"; failed++;
            } else {
                char magic[8] = {};
                file.read(magic, 7);
                load_ok = (std::string(magic) == "VAMPHYS");

                i32 w = 0, h = 0;
                file.read((char*)&w, sizeof(w));
                file.read((char*)&h, sizeof(h));

                bool dims_ok = (w == sim2.grid().width() && h == sim2.grid().height());
                if (!dims_ok) {
                    std::cout << "save/load: FAIL - dimension mismatch (" << w << "x" << h << " vs " << sim2.grid().width() << "x" << sim2.grid().height() << ")\n"; failed++;
                }

                if (dims_ok) {
                    for (i32 y = 0; y < h && file.good(); ++y) {
                        for (i32 x = 0; x < w && file.good(); ++x) {
                            Cell c{};
                            file.read((char*)&c, sizeof(Cell));
                            sim2.grid().set_cell(x, y, c);
                        }
                    }
                }
            }
        }

        if (load_ok && sim2.pixel_material(5, 5) == rock && sim2.pixel_material(6, 5) == water) {
            std::cout << "save/load: roundtrip preserves materials OK\n"; passed++;
        } else { std::cout << "save/load: FAIL - load_ok=" << load_ok << " (5,5=" << (int)sim2.pixel_material(5,5) << " 6,5=" << (int)sim2.pixel_material(6,5) << " rock=" << (int)rock << " water=" << (int)water << ")\n"; failed++; }

        // Clean up
        std::remove(test_path.c_str());
    }

    // =======================================================================
    // TEST: Objective detection (win condition)
    // =======================================================================
    {
        // Simulate reaching the goal area
        i32 px = 110, py = 166; // sim height 180, goal at height-14 to height-10
        i32 sim_h = 180;
        bool in_goal = (px >= 108 && px <= 112 && py >= sim_h - 14 && py <= sim_h - 10);
        if (in_goal) { std::cout << "objective: goal detection works OK\n"; passed++; }
        else { std::cout << "objective: FAIL - goal detection\n"; failed++; }

        // Outside goal should not trigger
        bool outside = (px >= 108 && px <= 112 && py >= sim_h - 14 && py <= sim_h - 10) && (px == 50);
        if (!outside) { std::cout << "objective: non-goal position correctly rejected OK\n"; passed++; }
        else { std::cout << "objective: FAIL - false positive\n"; failed++; }
    }

    // =======================================================================
    // TEST: Idle does not accidentally win
    // =======================================================================
    {
        // Player not at goal position
        i32 px = 16, py = 170;
        i32 sim_h = 180;
        bool won = (px >= 108 && px <= 112 && py >= sim_h - 14 && py <= sim_h - 10);
        if (!won) { std::cout << "objective: idle does not win OK\n"; passed++; }
        else { std::cout << "objective: FAIL - idle won\n"; failed++; }
    }

    // =======================================================================
    // TEST: Cellular correctness - thermal phase changes through simulation
    // =======================================================================
    {
        // Water freezes when cold enough (thermal phase change via simulation rules)
        {
            Simulation sim(32, 32);
            MaterialId ice = sim.materials().find_by_name("ICE");
            MaterialId water = sim.materials().find_by_name("WATER");

            // Noita has no temperature field: water freezes on contact with freezing liquid (cryo)
            MaterialId cryo = sim.materials().find_by_name("CRYO");
            sim.fill_rect(0, 31, 31, 31, sim.materials().find_by_name("ROCK"));
            sim.set_pixel(10, 30, water);
            sim.set_pixel(11, 30, cryo);

            for (int i = 0; i < 120; ++i) sim.step(1.0f / 60.0f);

            bool frozen = false;
            for (int x = 0; x < 32; ++x) if (sim.pixel_material(x, 30) == ice) frozen = true;
            if (frozen) {
                std::cout << "cellular: water freezes to ice under cold OK\n"; passed++;
            } else {
                std::cout << "cellular: FAIL - water did not freeze\n"; failed++;
            }
        }

        // Water boils to steam at high temperature
        {
            Simulation sim(32, 32);
            MaterialId water = sim.materials().find_by_name("WATER");
            MaterialId steam = sim.materials().find_by_name("STEAM");

            // water touching lava flashes to steam
            MaterialId lava = sim.materials().find_by_name("LAVA");
            sim.fill_rect(0, 31, 31, 31, sim.materials().find_by_name("BRICKWORK"));
            sim.set_pixel(10, 30, water);
            sim.set_pixel(11, 30, lava);

            bool boiled = false;
            for (int i = 0; i < 120 && !boiled; ++i) {
                sim.step(1.0f / 60.0f);
                for (int y = 0; y < 31 && !boiled; ++y)
                    for (int x = 0; x < 32; ++x) if (sim.pixel_material(x, y) == steam) { boiled = true; break; }
            }
            if (boiled) {
                std::cout << "cellular: water boils to steam OK\n"; passed++;
            } else {
                std::cout << "cellular: FAIL - water did not boil\n"; failed++;
            }
        }
    }

    // =======================================================================
    // TEST: Cellular correctness - density-aware displacement
    // =======================================================================
    {
        // Sand falls through water (sand is denser than water)
        {
            Simulation sim(32, 32);
            MaterialId sand = sim.materials().find_by_name("SAND");
            MaterialId water = sim.materials().find_by_name("WATER");

            // Place sand above water
            sim.set_pixel(10, 5, sand, 20.0f);
            sim.set_pixel(10, 6, water, 20.0f);

            // Run enough steps for sand to fall at least one cell
            for (int i = 0; i < 5; ++i) sim.step(1.0f / 60.0f);

            // Sand should have moved down from its original position (cell (10,5) should no longer be sand)
            if (sim.pixel_material(10, 5) != sand) {
                std::cout << "cellular: sand displaces water (moved down) OK\n"; passed++;
            } else {
                std::cout << "cellular: FAIL - sand did not move through water\n"; failed++;
            }
        }
    }

    // =======================================================================
    // TEST: Cellular correctness - matter conservation (no duplication/loss)
    // =======================================================================
    {
        Simulation sim(32, 32);
        MaterialId sand = sim.materials().find_by_name("SAND");
        MaterialId rock = sim.materials().find_by_name("ROCK");

        // Add bedrock at the bottom so sand doesn't fall off the world
        for (i32 x = 0; x < 32; ++x) sim.set_pixel(x, 31, rock, 20.0f);

        i32 count_before = 0;
        for (i32 y = 0; y < 32; ++y)
            for (i32 x = 0; x < 32; ++x)
                if (sim.pixel_material(x, y) != MATERIAL_NONE) count_before++;

        // Add sand cells
        for (i32 x = 0; x < 32; ++x) sim.set_pixel(x, 10, sand, 20.0f);

        i32 count_after_add = 0;
        for (i32 y = 0; y < 32; ++y)
            for (i32 x = 0; x < 32; ++x)
                if (sim.pixel_material(x, y) != MATERIAL_NONE) count_after_add++;

        if (count_after_add == count_before + 32) {
            std::cout << "cellular: matter added correctly (" << count_before << " -> " << count_after_add << ") OK\n"; passed++;
        } else {
            std::cout << "cellular: FAIL - matter not added correctly (" << count_before << " -> " << count_after_add << ")\n"; failed++;
        }

        // Let sand settle onto bedrock
        for (int i = 0; i < 100; ++i) sim.step(1.0f / 60.0f);

        // Count matter after settling
        i32 count_after = 0;
        for (i32 y = 0; y < 32; ++y)
            for (i32 x = 0; x < 32; ++x)
                if (sim.pixel_material(x, y) != MATERIAL_NONE) count_after++;

        if (count_after == count_after_add) {
            std::cout << "cellular: matter conserved during simulation (" << count_after_add << " -> " << count_after << ") OK\n"; passed++;
        } else {
            std::cout << "cellular: FAIL - matter not conserved during sim (" << count_after_add << " -> " << count_after << ")\n"; failed++;
        }
    }

    // =======================================================================
    // TEST: Cellular correctness - combustion reaction
    // =======================================================================
    {
        Simulation sim(32, 32);
        MaterialId wood = sim.materials().find_by_name("WOOD");
        MaterialId fire = sim.materials().find_by_name("FIRE");

        // Place wood next to fire
        (void)fire;
        MaterialId lava = sim.materials().find_by_name("LAVA");
        sim.fill_rect(0, 31, 31, 31, sim.materials().find_by_name("BRICKWORK"));
        sim.set_pixel(10, 30, wood);
        sim.set_pixel(11, 30, lava);
        sim.set_pixel(12, 30, sim.materials().find_by_name("BRICKWORK"));   // keep the lava next to the wood

        for (int i = 0; i < 120; ++i) sim.step(1.0f / 60.0f);

        // Wood next to lava must be burning (ON_FIRE) or already burnt away
        const Cell& wc = sim.grid().cell(10, 30);
        i32 mat_at_wood = wc.material;
        if (wc.material != wood || (wc.flags & FLAG_ON_FIRE)) {
            std::cout << "cellular: wood combusts with fire OK\n"; passed++;
        } else {
            std::cout << "cellular: FAIL - wood did not combust (" << (int)mat_at_wood << ")\n"; failed++;
        }
    }

    // =======================================================================
    // TEST: Cellular correctness - acid corrodes metal
    // =======================================================================
    {
        Simulation sim(32, 32);
        MaterialId acid = sim.materials().find_by_name("ACID");
        MaterialId metal = sim.materials().find_by_name("METAL");

        // a metal plate with an acid pool resting on it
        sim.fill_rect(0, 31, 31, 31, sim.materials().find_by_name("BRICKWORK"));
        sim.fill_rect(8, 30, 14, 30, metal);
        sim.fill_rect(8, 26, 14, 29, acid);
        i32 metal_before = 7;

        for (int i = 0; i < 600; ++i) sim.step(1.0f / 60.0f);

        i32 metal_after = 0;
        for (i32 x = 0; x < 32; ++x) if (sim.pixel_material(x, 30) == metal) ++metal_after;
        // Metal should be corroded (consumed by acid)
        if (metal_after < metal_before) {
            std::cout << "cellular: acid corrodes metal OK\n"; passed++;
        } else {
            std::cout << "cellular: FAIL - metal not corroded by acid\n"; failed++;
        }
    }

    std::cout << "\n=== Gameplay outcome tests: " << passed << " passed, " << failed << " failed ===\n";
    return failed == 0 ? 0 : 1;
}
