#include "ui/pixels.h"

#include <algorithm>
#include <cmath>

namespace mixbar::ui {

namespace {

// The part of a Gaussian of this width that lies left of x.
float Below(float x, float sigma) {
    return 0.5f * (1.0f + std::erf(x / (sigma * 1.41421356f)));
}

}  // namespace

Pixels Shrink(const Pixels& source, int width, int height) {
    if (width <= 0 || height <= 0 || width > source.width || height > source.height ||
        (width == source.width && height == source.height))
        return source;
    Pixels out{width, height, std::vector<uint32_t>(static_cast<size_t>(width) * height)};
    const double kx = static_cast<double>(source.width) / width, ky = static_cast<double>(source.height) / height;
    for (int y = 0; y < height; ++y) {
        const double y0 = y * ky, y1 = (y + 1) * ky;
        for (int x = 0; x < width; ++x) {
            const double x0 = x * kx, x1 = (x + 1) * kx;
            double sum[4] = {}, area = 0;
            for (int sy = static_cast<int>(y0); sy < source.height && sy < y1; ++sy) {
                const double h = std::min<double>(sy + 1, y1) - std::max<double>(sy, y0);
                for (int sx = static_cast<int>(x0); sx < source.width && sx < x1; ++sx) {
                    const double a = h * (std::min<double>(sx + 1, x1) - std::max<double>(sx, x0));
                    const uint32_t p = source.data[static_cast<size_t>(sy) * source.width + sx];
                    for (int c = 0; c < 4; ++c) sum[c] += a * ((p >> (8 * c)) & 255);
                    area += a;
                }
            }
            uint32_t p = 0;
            for (int c = 0; c < 4; ++c) p |= static_cast<uint32_t>(sum[c] / area + 0.5) << (8 * c);
            out.data[static_cast<size_t>(y) * width + x] = p;
        }
    }
    return out;
}

int BestIconSize(const std::vector<int>& sizes, int wanted) {
    int enough = 0, largest = 0;
    for (int s : sizes) {
        largest = std::max(largest, s);
        if (s >= wanted && (!enough || s < enough)) enough = s;
    }
    return enough ? enough : largest;
}

float BoxShadow(float x, float y, float halfWidth, float halfHeight, float radius, float sigma) {
    radius = std::min(radius, std::min(halfWidth, halfHeight));
    // Across, the blur of a row of the box has a closed form. Down, the rows are added up, weighted
    // by the Gaussian; eight steps are more than 8 bits can tell from the exact integral.
    const float top = std::max(-halfHeight, y - 3 * sigma), bottom = std::min(halfHeight, y + 3 * sigma);
    if (bottom <= top) return 0;
    constexpr int kSteps = 8;
    const float step = (bottom - top) / kSteps;
    float sum = 0;
    for (int i = 0; i < kSteps; ++i) {
        const float a = top + i * step, row = a + step / 2;
        const float into = std::max(0.0f, std::fabs(row) - (halfHeight - radius));  // into the corner
        const float half = halfWidth - radius + std::sqrt(std::max(0.0f, radius * radius - into * into));
        sum += (Below(x + half, sigma) - Below(x - half, sigma)) * (Below(a + step - y, sigma) - Below(a - y, sigma));
    }
    return std::clamp(sum, 0.0f, 1.0f);
}

}  // namespace mixbar::ui
