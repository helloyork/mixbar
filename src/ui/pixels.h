// Pictures in memory, and the arithmetic on pixels that needs no graphics device.
#pragma once

#include <cstdint>
#include <vector>

namespace mixbar::ui {

// Premultiplied, 0xAARRGGBB, rows from the top without gaps. Kept in ordinary memory, so it outlives
// any graphics device; a device makes its own copy the first time it draws one (Canvas::Image).
struct Pixels {
    int width = 0, height = 0;
    std::vector<uint32_t> data;
};

// Makes a picture smaller by averaging: each new pixel is the mean of exactly the area it covers, so
// thin lines get lighter instead of breaking up. Returns the source when it is no larger.
Pixels Shrink(const Pixels& source, int width, int height);

// The smallest of the sizes that is at least `wanted`, else the largest: an icon is made smaller well
// and larger badly. 0 when there are none.
int BestIconSize(const std::vector<int>& sizes, int wanted);

// How dark the shadow of a rounded box is at a point: 1 where nothing of the light gets through, 0 far
// away. The box is centred on the origin; everything is in the same unit, `sigma` is the blur's
// standard deviation.
float BoxShadow(float x, float y, float halfWidth, float halfHeight, float radius, float sigma);

}  // namespace mixbar::ui
