#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

/**
    DuckCurve

    The duck's shape: the gain over one Rate division, drawn as points that
    run from the start of the division (x = 0) to its end (x = 1), each at a
    height from y = 0 (all of Depth down) to y = 1 (unity). A smooth curve
    joins them that never overshoots a point (a monotone cubic), so a curve
    held flat stays flat and a step stays a step.

    Plain data and pure functions: the engine samples it into a table, the
    editor draws and edits it, and the processor keeps it with presets and
    the project as a CURVE tree of POINT children.
*/
namespace DuckCurve
{
    struct Point
    {
        float x = 0.0f;
        float y = 1.0f;

        bool operator== (const Point& other) const noexcept
        {
            return std::abs (x - other.x) < 1.0e-4f && std::abs (y - other.y) < 1.0e-4f;
        }
    };

    using Points = std::vector<Point>;

    /** The fewest and most points a curve has: its two ends, and up to 14 between. */
    constexpr size_t kMinPoints = 2;
    constexpr size_t kMaxPoints = 16;

    /** How close two neighbouring points may come, as a fraction of the division. */
    constexpr float kMinGap = 0.01f;

    /** One of the curves the SHAPE keys load. */
    struct Shape
    {
        const char* name;
        Points      points;
    };

    /** PUMP, SNAP, GATE, RAMP, SWELL and OFFBEAT, in the SHAPE keys' order. */
    inline const std::array<Shape, 6>& shapes()
    {
        static const std::array<Shape, 6> list {{
            { "Pump",    { { 0.0f, 0.0f }, { 0.06f, 0.02f }, { 0.5f, 0.9f }, { 1.0f, 1.0f } } },
            { "Snap",    { { 0.0f, 0.0f }, { 0.1f, 0.04f },  { 0.22f, 0.97f }, { 1.0f, 1.0f } } },
            { "Gate",    { { 0.0f, 0.0f }, { 0.4f, 0.0f },   { 0.44f, 1.0f }, { 1.0f, 1.0f } } },
            { "Ramp",    { { 0.0f, 0.0f }, { 0.5f, 0.5f },   { 1.0f, 1.0f } } },
            { "Swell",   { { 0.0f, 0.0f }, { 0.55f, 0.12f }, { 1.0f, 1.0f } } },
            { "Offbeat", { { 0.0f, 1.0f }, { 0.38f, 0.04f }, { 0.62f, 0.04f }, { 1.0f, 1.0f } } },
        }};
        return list;
    }

    /** The curve a fresh Ducker starts with: PUMP. */
    inline const Points& defaultPoints() { return shapes()[0].points; }

    /** The curve's height at `x` (0 to 1), 0 to 1. */
    inline float valueAt (const Points& p, float x) noexcept
    {
        const size_t n = p.size();
        if (n == 0)
            return 1.0f;
        if (n == 1 || x <= p.front().x)
            return p.front().y;
        if (x >= p.back().x)
            return p.back().y;

        size_t k = 0;
        while (k < n - 2 && x > p[k + 1].x)
            ++k;

        auto slope = [&p] (size_t i) { return (p[i + 1].y - p[i].y) / std::max (1.0e-4f, p[i + 1].x - p[i].x); };
        auto tangent = [&] (size_t i)
        {
            if (i == 0)     return slope (0);
            if (i == n - 1) return slope (n - 2);
            const float a = slope (i - 1);
            const float b = slope (i);
            return a * b <= 0.0f ? 0.0f : 2.0f / (1.0f / a + 1.0f / b);   // flat at a peak or a dip
        };

        const float h  = std::max (1.0e-4f, p[k + 1].x - p[k].x);
        const float s  = (x - p[k].x) / h;
        const float s2 = s * s;
        const float s3 = s2 * s;
        const float y  = (2.0f * s3 - 3.0f * s2 + 1.0f) * p[k].y
                       + (s3 - 2.0f * s2 + s) * tangent (k) * h
                       + (-2.0f * s3 + 3.0f * s2) * p[k + 1].y
                       + (s3 - s2) * tangent (k + 1) * h;
        return std::clamp (y, 0.0f, 1.0f);
    }

    /** Where the curve is lowest (its first lowest point), 0 to 1: in KEY
        mode the curve waits there while the key stays loud. */
    inline float lowestX (const Points& p) noexcept
    {
        if (p.empty())
            return 0.0f;
        size_t lowest = 0;
        for (size_t i = 1; i < p.size(); ++i)
            if (p[i].y < p[lowest].y - 1.0e-4f)
                lowest = i;
        return p[lowest].x;
    }

    /** Any list of points made into a curve: finite, in order, in 0..1, the
        ends at x = 0 and x = 1, neighbours at least kMinGap apart, from 2 to
        16 of them. Fewer than two usable points is the default curve. */
    inline Points sanitised (const Points& in)
    {
        Points p;
        for (const auto& q : in)
            if (std::isfinite (q.x) && std::isfinite (q.y))
                p.push_back ({ std::clamp (q.x, 0.0f, 1.0f), std::clamp (q.y, 0.0f, 1.0f) });

        if (p.size() < kMinPoints)
            return defaultPoints();

        std::stable_sort (p.begin(), p.end(), [] (const Point& a, const Point& b) { return a.x < b.x; });
        if (p.size() > kMaxPoints)
        {
            const Point last = p.back();
            p.resize (kMaxPoints - 1);
            p.push_back (last);
        }

        p.front().x = 0.0f;
        p.back().x  = 1.0f;

        // Drop any inner point that crowds its neighbour; the ends stay.
        Points spaced { p.front() };
        for (size_t i = 1; i + 1 < p.size(); ++i)
            if (p[i].x - spaced.back().x >= kMinGap && 1.0f - p[i].x >= kMinGap)
                spaced.push_back (p[i]);
        spaced.push_back (p.back());
        return spaced;
    }

    /** Which SHAPE key's curve this is, or -1 for a curve of the user's own. */
    inline int matchingShape (const Points& p)
    {
        for (size_t i = 0; i < shapes().size(); ++i)
            if (shapes()[i].points == p)
                return (int) i;
        return -1;
    }

    inline const juce::Identifier& curveTag() { static const juce::Identifier id { "CURVE" }; return id; }
    inline const juce::Identifier& pointTag() { static const juce::Identifier id { "POINT" }; return id; }

    /** The curve as a CURVE tree of POINT children (x, y). */
    inline juce::ValueTree toTree (const Points& p)
    {
        juce::ValueTree tree (curveTag());
        for (const auto& q : p)
        {
            juce::ValueTree point (pointTag());
            point.setProperty ("x", q.x, nullptr);
            point.setProperty ("y", q.y, nullptr);
            tree.appendChild (point, nullptr);
        }
        return tree;
    }

    /** A CURVE tree back as a curve. Anything else, or one too damaged to
        use, is the default curve. */
    inline Points fromTree (const juce::ValueTree& tree)
    {
        if (! tree.hasType (curveTag()))
            return defaultPoints();

        Points p;
        for (const auto& point : tree)
            if (point.hasType (pointTag()) && point.hasProperty ("x") && point.hasProperty ("y"))
                p.push_back ({ (float) point.getProperty ("x"), (float) point.getProperty ("y") });
        return sanitised (p);
    }
}
