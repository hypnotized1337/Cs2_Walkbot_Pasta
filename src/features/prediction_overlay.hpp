#pragma once

#include <config/misc.hpp>
#include <features/visuals/visuals.hpp>
#include <game/body/body.hpp>
#include <render/draw.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>

namespace features::prediction_overlay
{
// Draws a body moved by `offset`: where the prediction puts the enemy, at true scale. `project` turns a world point into
// a screen point, or nothing when it is behind the camera.
template<class Project>
void draw(render::draw::draw_list& draw_list, const game::skeleton_reader::data& bones, const foundation::vec3& offset,
          const int style, const render::draw::rgba color, Project&& project)
{
    const auto line = [&](const foundation::vec3& from, const foundation::vec3& to, const float thickness)
    {
        const std::optional<foundation::vec2> a = project(from);
        const std::optional<foundation::vec2> b = project(to);
        if (a && b)
            draw_list.add_line(a->x, a->y, b->x, b->y, color, thickness);
    };
    foundation::vec3 low{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                         std::numeric_limits<float>::max()};
    foundation::vec3 high{-low.x, -low.y, -low.z};
    for (const auto& [from, to] : visuals::player_t::skeleton_connections)
    {
        const auto a = bones.get_position(from);
        const auto b = bones.get_position(to);
        // A bone the model does not have reads as the map origin.
        if (a.length_sqr() == 0.0f || b.length_sqr() == 0.0f)
            continue;
        for (const auto& point : {a, b})
        {
            low = {std::min(low.x, point.x), std::min(low.y, point.y), std::min(low.z, point.z)};
            high = {std::max(high.x, point.x), std::max(high.y, point.y), std::max(high.z, point.z)};
        }
        if (style == config::general_profile::walk_bot::prediction_skeleton)
            line(a + offset, b + offset, 1.5f);
    }
    if (style != config::general_profile::walk_bot::prediction_box || low.x > high.x)
        return;
    // The bones run through the middle of the body; the box goes around it.
    low = low + offset - foundation::vec3{7.0f, 7.0f, 4.0f};
    high = high + offset + foundation::vec3{7.0f, 7.0f, 7.0f};
    std::array<foundation::vec3, 8> corners{};
    for (std::size_t i = 0; i < corners.size(); ++i)
        corners[i] = {(i & 1u) ? high.x : low.x, (i & 2u) ? high.y : low.y, (i & 4u) ? high.z : low.z};
    for (std::size_t i = 0; i < corners.size(); ++i)
        for (const std::size_t axis : {1u, 2u, 4u})
            if ((i & axis) == 0)
                line(corners[i], corners[i | axis], 1.5f);
}
} // namespace features::prediction_overlay
