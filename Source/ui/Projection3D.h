#pragma once

#include <algorithm>
#include <cmath>

/**
 * The camera of the helix view, free of JUCE so that it can be tested alone.
 *
 * All lengths are in strand radii, and none is stretched: what is on screen has
 * the proportions of the geometry that is heard. The DNA lies on its side to
 * fit a landscape panel: its axis runs from left to right, the listener's
 * right is up, and the front faces the viewer. That is a rotation, not a
 * mirror image, so a right-handed helix also looks right-handed.
 */
namespace dnaorbit::ui
{
    struct Projection3D
    {
        static constexpr double cameraDistance = 8.0;
        /** Turns of real DNA that are always in view. */
        static constexpr double visibleTurns = 2.2;

        struct Projected
        {
            double x = 0.0, y = 0.0; ///< pixels
            double scale = 1.0;      ///< pixels per strand radius at that depth
        };

        double scale = 1.0, originX = 0.0, originY = 0.0;

        /** x: right, y: front, z: along the DNA. */
        Projected project (double x, double y, double z) const noexcept
        {
            const double local = scale * cameraDistance / std::max (0.1, cameraDistance - y);
            return { originX + local * z, originY - local * x, local };
        }

        /** Half the length of DNA that fits the component, at the depth of the axis. */
        double halfLength (double width) const noexcept { return 0.5 * width / scale; }

        /** realPitch: height of a turn of real DNA. Changing the shape must not zoom the view. */
        static Projection3D fit (double width, double height, double realPitch) noexcept
        {
            constexpr double tallest = 2.0 * 1.35; // two strands with their beads, nearer than the axis
            Projection3D p;
            p.scale = std::max (1.0, std::min (width / (visibleTurns * realPitch), height / tallest));
            p.originX = 0.5 * width;
            p.originY = 0.5 * height;
            return p;
        }

        /** 0 (farthest strand) .. 1 (nearest), for fog and drawing order. */
        static double depth01 (double y) noexcept { return std::clamp (0.5 * (y + 1.0), 0.0, 1.0); }
    };
}
