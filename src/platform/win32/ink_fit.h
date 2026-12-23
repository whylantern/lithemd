#pragma once

#include <vector>

namespace inkfit {

struct Point {
    float x = 0.0f;
    float y = 0.0f;
};

// Converts a sampled polyline into a chain of cubic Bezier curves using the
// Windows Tablet PC Ink COM API (IInkDisp::CreateStroke + get_BezierPoints).
// On success the output holds 3 * N + 1 control points in the input coordinate
// space: every run of four consecutive points (sharing endpoints) is one cubic.
// Returns false when the Ink component is unavailable or the input cannot be
// fitted, in which case callers should keep their existing fallback rendering.
bool FitCubicChain(const std::vector<Point>& points, std::vector<Point>& out);

}  // namespace inkfit