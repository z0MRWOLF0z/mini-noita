// Detailed debug test for cellular matter conservation
#include "vampphysics/core.h"
#include "vampphysics/material.h"
#include "vampphysics/simulation.h"
#include <iostream>

using namespace vampphysics;

int main() {
    Simulation sim(32, 32);
    MaterialId rock = sim.materials().find_by_name("ROCK");
    MaterialId sand = sim.materials().find_by_name("SAND");

    // Add bedrock at the bottom
    for (i32 x = 0; x < 32; ++x) sim.set_pixel(x, 31, rock, 20.0f);
    // Add sand at row 10
    for (i32 x = 0; x < 32; ++x) sim.set_pixel(x, 10, sand, 20.0f);

    // Print row 10 and 11 before step
    std::cout << "Before step:\n";
    for (i32 x = 0; x < 5; ++x) {
        std::cout << "  (" << x << ",10)=" << (int)sim.pixel_material(x,10)
                  << " (" << x << ",11)=" << (int)sim.pixel_material(x,11) << "\n";
    }

    sim.step(1.0f / 60.0f);

    // Print row 10 and 11 after step
    std::cout << "After step:\n";
    for (i32 x = 0; x < 5; ++x) {
        std::cout << "  (" << x << ",10)=" << (int)sim.pixel_material(x,10)
                  << " (" << x << ",11)=" << (int)sim.pixel_material(x,11) << "\n";
    }

    // Count all cells
    i32 count = 0, sandCount = 0, rockCount = 0;
    for (i32 y = 0; y < 32; ++y) {
        for (i32 x = 0; x < 32; ++x) {
            MaterialId m = sim.pixel_material(x, y);
            if (m != MATERIAL_NONE) count++;
            if (m == sand) sandCount++;
            if (m == rock) rockCount++;
        }
    }
    std::cout << "Total: " << count << " sand: " << sandCount << " rock: " << rockCount << "\n";

    // Show all sand positions
    std::cout << "Sand positions:\n";
    for (i32 y = 0; y < 32; ++y) {
        for (i32 x = 0; x < 32; ++x) {
            if (sim.pixel_material(x, y) == sand) {
                std::cout << "  (" << x << "," << y << ")\n";
            }
        }
    }

    return 0;
}
