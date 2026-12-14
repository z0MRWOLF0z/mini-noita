#include "vampphysics/core.h"
#include <algorithm>

namespace vampphysics {

Color Color::from_temperature(f32 celsius) {
    if (celsius <= TEMP_WATER_FREEZE) {
        f32 t = std::clamp((celsius + 50.0f) / 50.0f, 0.0f, 1.0f);
        return Color{(u8)(100 + 155 * t), (u8)(150 + 105 * t), 255, 255};
    }
    if (celsius < TEMP_WATER_BOIL) {
        return Color{255, 255, 255, 255};
    }
    f32 t = std::clamp((celsius - TEMP_WATER_BOIL) / 900.0f, 0.0f, 1.0f);
    u8 r = 255;
    u8 g = (u8)(255 * (1.0f - t));
    u8 b = (u8)(255 * (1.0f - t));
    return Color{r, g, b, 255};
}

} // namespace vampphysics
