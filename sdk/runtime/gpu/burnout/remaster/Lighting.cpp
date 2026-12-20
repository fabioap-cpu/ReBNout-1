#include "gpu/burnout/remaster/Lighting.h"
#include <algorithm>
#include <cmath>

namespace gpu::remaster {
namespace {
float dot(const Row& a, const Row& b) {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}
float length(const Row& a) { return std::sqrt(dot(a, a)); }
Row unit(const Row& a) {
    float d = std::max(length(a), 1.e-6f);
    return {a[0]/d, a[1]/d, a[2]/d, 0};
}
Row cross(const Row& a, const Row& b) {
    return {a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0], 0};
}
} // namespace

bool Camera::readWorld(const Registers& c, const float* fog, bool gloss) {
    if (directional || (measured && !gloss)) return false;
    auto w = length(c[99]);
    auto x = length(c[96]);
    auto y = length(c[97]);
    if (!(w > 0.95f && w < 1.05f && x > 0.25f && x < 10 && y > 0.25f && y < 10)) return false;
    Row horizontal = unit(c[96]), vertical = unit(c[97]), ahead = unit(c[99]);
    if (std::abs(dot(horizontal, vertical)) > 0.02f || std::abs(dot(horizontal, ahead)) > 0.02f ||
        std::abs(dot(vertical, ahead)) > 0.02f) return false;
    Row position{};
    for (unsigned i = 0; i < 3; ++i) {
        position[i] = -(horizontal[i] * c[96][3] / x + vertical[i] * c[97][3] / y + ahead[i] * c[99][3] / w);
        if (!std::isfinite(position[i]) || std::abs(position[i]) > 1.e6f) return false;
    }
    halfWidth = w / x;
    halfHeight = w / y;
    right = horizontal;
    up = vertical;
    forward = ahead;
    eye = position;
    // Invert the depth projection used by depth-tested screen billboards.
    // The W row has unit length in racing views. Keep its actual scale for
    // auxiliary cameras and construct the inversion in double precision.
    screen = {c[58][0]/halfWidth, c[58][1]/halfHeight, c[59][0], c[59][1]};
    double numerator=0, denominator=0;
    for (unsigned k=0;k<3;++k) {
        numerator+=double(c[98][k])*c[99][k];
        denominator+=double(c[99][k])*c[99][k];
    }
    const double scale = numerator/denominator;
    depthScale = float(scale);
    depthBias = float((c[98][3]-scale*c[99][3])/w);
    fogRed = fog[0];
    fogGreen = fog[1];
    fogBlue = fog[2];
    measured = true;

    // GLOSS stores the incident direction in world space. A vehicle
    // material uses object space and must never overwrite this vector.
    if (gloss && length(c[100]) > 0.9f && length(c[100]) < 1.1f && c[100][1] < -0.02f) {
        sun = unit({-c[100][0], -c[100][1], -c[100][2], 0});
        for (unsigned i = 0; i < 3; ++i)
            sunlight[i] = std::isfinite(c[102][i]) ? std::clamp(c[102][i], 0.0f, 1.4f) : 0.0f;
        directional = true;
    }
    return true;
}

ShadowViews::ShadowViews(const Camera& c) {
    // All centres are snapped in the world. The light basis is independent
    // of camera rotation, keeping a stationary surface on a fixed texel grid.
    const Row horizontal = std::abs(c.sun[1]) < 0.995f ? unit(cross({0, 1, 0, 0}, c.sun)) : Row{1, 0, 0, 0};
    const Row upright = unit(cross(c.sun, horizontal));
    auto basis = [&](const Row& axis, float scale = 1.0f) -> Row {
        return {dot(axis, c.right)*scale, dot(axis, c.up)*scale, dot(axis, c.forward)*scale, 0};
    };
    auto centre = [&](const Row& axis, float ahead, float radius) {
        const float spacing = 2 * radius / size;
        const float origin = dot(axis, c.eye);
        const float snapped = std::round((origin + dot(axis, c.forward)*ahead) / spacing) * spacing;
        return (origin - snapped) / radius;
    };
    auto transform = [](const Row& axis, float scale, float offset) -> Row {
        return {axis[0]*scale, axis[1]*scale, axis[2]*scale, offset};
    };
    side = basis(horizontal);
    vertical = basis(upright);
    depth = basis(c.sun, -1.0f / depthRange);
    // SceneTransform returns whole-target clip coordinates. Undo this
    // player's viewport before projecting the casters into light space.
    const Row& v = c.viewport;
    const Row projection{c.halfWidth / v[2], c.halfHeight / v[3],
                         1 - 2*v[0] - v[2], -1 + 2*v[1] + v[3]};

    struct Split { float ahead, radius, end; };
    constexpr Split ranges[cascades] = {{4.5f, 10, 7}, {17, 37, 26}, {58, 133, 95}};
    for (unsigned i = 0; i < cascades; ++i) {
        const auto [ahead, radius, end] = ranges[i];
        const float offsetX = centre(horizontal, ahead, radius);
        const float offsetY = centre(upright, ahead, radius);
        const float scale = 1 / radius;
        cascade[i] = {offsetX, offsetY, scale, end};
        views[i] = {transform(side, scale, offsetX), transform(vertical, scale, offsetY),
                    transform(depth, 1, 0.5f), projection};
    }
    // Store the extra two offsets and scale in the unused axis lanes.
    const Row east{1,0,0,0}, north{0,0,1,0}, up{0,1,0,0};
    side[3] = centre(east, 11, contactRadius);
    vertical[3] = centre(north, 11, contactRadius);
    depth[3] = 1 / contactRadius;
    views[contact] = {transform(basis(east), depth[3], side[3]),
                      transform(basis(north), depth[3], vertical[3]),
                      transform(basis(up), 1 / depthRange, 0.5f), projection};
}

} // namespace gpu::remaster
