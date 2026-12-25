#pragma once

#include <algorithm>
#include <cmath>

/**
 * The shape of B-DNA, and where its phosphates are relative to a listener on
 * its axis. The single source for both the sound and the picture. JUCE-free.
 *
 * Lengths are in angstroms here; everything downstream works in multiples of
 * the strand radius, so the real proportions survive any magnification.
 * Sources for every number: docs/commercial-upgrade/decisions/ADR-021.
 *
 * Axes: x right, y front, z along the DNA. Azimuth is counted from the front
 * towards the left (counter-clockwise from above), as a right-handed helix
 * turns when followed upwards. At turns == 0 the minor groove faces the front.
 */
namespace dnaorbit::dna
{
    constexpr double pi = 3.14159265358979323846;
    constexpr double twoPi = 2.0 * pi;

    constexpr double phosphateRadius    = 8.9;    ///< angstroms from the axis
    constexpr double risePerBasePair    = 3.32;   ///< angstroms along the axis
    constexpr double basePairsPerTurn   = 10.5;   ///< in solution
    constexpr double strandAngleDegrees = 144.0;  ///< between the two phosphates of a pair, across the minor groove
    constexpr double strandHeightOffset = 0.78;   ///< angstroms between those two phosphates along the axis
    /** Sound in hydrated B-DNA fibres (1.9 km/s) over sound in water (1.5 km/s). */
    constexpr double strandSpeedRatio   = 1900.0 / 1500.0;

    struct Shape
    {
        double strandAngle = strandAngleDegrees;
        double pairsPerTurn = basePairsPerTurn;
        double rise = risePerBasePair;
        bool   rightHanded = true;

        bool operator== (const Shape&) const = default; // NOLINT(clang-diagnostic-float-equal): exact on purpose

        /** Height of one full turn, in strand radii. */
        double pitch() const noexcept { return pairsPerTurn * rise / phosphateRadius; }

        /** Length of strand per unit of height. */
        double strandLengthPerHeight() const noexcept { return std::hypot (twoPi, pitch()) / pitch(); }
    };

    struct Point { double x = 0.0, y = 0.0, z = 0.0; };

    /**
     * A phosphate, in strand radii.
     *
     * strand 0 is on the left when the minor groove faces the front, and its
     * 5'->3' direction points down; strand 1 is its antiparallel partner.
     * pair counts base pairs along the DNA from a fixed one; turns is how far
     * the listener has travelled up through the DNA, in helical turns.
     */
    inline Point phosphate (const Shape& shape, int strand, double pair, double turns) noexcept
    {
        const double side = strand == 0 ? 1.0 : -1.0;
        const double hand = shape.rightHanded ? 1.0 : -1.0;
        const double along = pair / shape.pairsPerTurn;
        const double azimuth = hand * (side * 0.5 * shape.strandAngle * pi / 180.0
                                       + twoPi * (along - std::floor (along)));
        return { -std::sin (azimuth), std::cos (azimuth),
                 (along - turns) * shape.pitch() + side * 0.5 * strandHeightOffset / phosphateRadius };
    }

    /** The point of the continuous strand at a given height, in strand radii from the listener. */
    inline Point strandAtHeight (const Shape& shape, int strand, double height, double turns) noexcept
    {
        const double side = strand == 0 ? 1.0 : -1.0;
        const double hand = shape.rightHanded ? 1.0 : -1.0;
        const double along = (height - side * 0.5 * strandHeightOffset / phosphateRadius) / shape.pitch() + turns;
        const double azimuth = hand * (side * 0.5 * shape.strandAngle * pi / 180.0
                                       + twoPi * (along - std::floor (along)));
        return { -std::sin (azimuth), std::cos (azimuth), height };
    }
}
