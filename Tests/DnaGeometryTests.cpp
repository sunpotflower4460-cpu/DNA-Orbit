#include <juce_core/juce_core.h>
#include <complex>
#include "dsp/DnaGeometry.h"
#include "ui/Projection3D.h"

using namespace dnaorbit;

namespace
{
    /**
     * Strength of a layer line of the diffraction pattern: the brightest spot
     * of |sum over both strands|^2 along it. Continuous strands, as in the
     * classic theory (Cochran, Crick and Vand 1952).
     */
    double layerLine (const dna::Shape& shape, int line)
    {
        // Phase between the strands: half their angle each way, turned n times,
        // and their height offset.
        const double height = dna::strandHeightOffset / dna::phosphateRadius / shape.pitch();
        const double phase = line * (shape.strandAngle * dna::pi / 180.0 - dna::twoPi * height);
        const double strands = std::norm (1.0 + std::polar (1.0, phase)) / 4.0;
        double peak = 0.0;
        for (double x = 0.0; x < 20.0; x += 0.02)
        {
            // The Bessel function J_n as its integral, by the trapezoidal rule.
            double sum = 0.0;
            for (int i = 0; i < 64; ++i)
                sum += std::cos (line * dna::twoPi * i / 64.0 - x * std::sin (dna::twoPi * i / 64.0));
            peak = juce::jmax (peak, juce::square (sum / 64.0));
        }
        return strands * peak;
    }

    class DnaGeometryTests : public juce::UnitTest
    {
    public:
        DnaGeometryTests() : juce::UnitTest ("DnaGeometry", "DNAOrbit") {}

        void runTest() override
        {
            const dna::Shape real;

            beginTest ("The dimensions are those of B-DNA");
            {
                expectWithinAbsoluteError (real.pitch() * dna::phosphateRadius, 34.86, 0.01, "Angstroms per turn");
                for (int pair = -20; pair < 20; ++pair)
                    for (int strand = 0; strand < 2; ++strand)
                    {
                        const auto p = dna::phosphate (real, strand, pair, 0.3);
                        expectWithinAbsoluteError (std::hypot (p.x, p.y), 1.0, 1.0e-12);
                    }
                // 21 pairs are exactly two turns.
                const auto a = dna::phosphate (real, 0, 5, 0.0), b = dna::phosphate (real, 0, 26, 0.0);
                expectWithinAbsoluteError (a.x, b.x, 1.0e-9);
                expectWithinAbsoluteError (a.y, b.y, 1.0e-9);
                expectWithinAbsoluteError (b.z - a.z, 2.0 * real.pitch(), 1.0e-9);
            }

            beginTest ("It is right-handed, and left-handed on request");
            {
                // Following a right-handed helix upwards turns counter-clockwise
                // seen from above: x cross y points up, with x right and y front
                // being right-handed axes together with z up.
                for (const bool right : { true, false })
                    for (int strand = 0; strand < 2; ++strand)
                    {
                        auto shape = real;
                        shape.rightHanded = right;
                        const auto p = dna::phosphate (shape, strand, 3, 0.0), q = dna::phosphate (shape, strand, 4, 0.0);
                        const double turn = p.x * q.y - p.y * q.x;
                        expect (q.z > p.z);
                        expect (right ? turn > 0.0 : turn < 0.0);
                        expectWithinAbsoluteError (std::abs (std::asin (turn)), dna::twoPi / 10.5, 1.0e-9);
                    }
            }

            beginTest ("The picture is a rotation of the geometry, never a mirror image");
            {
                const auto camera = ui::Projection3D::fit (800.0, 400.0, real.pitch());
                const auto o = camera.project (0, 0, 0), right = camera.project (1.0e-3, 0, 0), along = camera.project (0, 0, 1.0e-3);
                // On screen: listener's right is up, the DNA's up is right, and
                // the front comes nearer. (screen right, screen up, towards the
                // viewer) = (z, x, y) is an even permutation of (x, y, z).
                expect (right.y < o.y && std::abs (right.x - o.x) < 1.0e-12);
                expect (along.x > o.x && std::abs (along.y - o.y) < 1.0e-12);
                expectGreaterThan (camera.project (0, 1, 0).scale, o.scale);
                expectGreaterThan (ui::Projection3D::depth01 (1.0), ui::Projection3D::depth01 (-1.0));
                // Not stretched.
                expectWithinAbsoluteError (o.y - right.y, along.x - o.x, 1.0e-12);
            }

            beginTest ("Both strands fit the view at any size");
            {
                for (const auto& [w, h] : { std::pair { 560.0, 230.0 }, { 720.0, 400.0 }, { 1380.0, 760.0 }, { 400.0, 900.0 } })
                {
                    const auto camera = ui::Projection3D::fit (w, h, real.pitch());
                    for (int i = 0; i < 64; ++i)
                    {
                        const double angle = dna::twoPi * i / 64.0;
                        const auto p = camera.project (std::sin (angle), std::cos (angle), 0.0);
                        expect (p.y > 0.0 && p.y < h);
                    }
                    expectGreaterThan (2.0 * camera.halfLength (w), 2.0 * real.pitch(), "Two turns in view");
                }
            }

            beginTest ("The strands are 144 degrees apart, which makes one groove wide and one narrow");
            {
                const auto a = dna::phosphate (real, 0, 0, 0.0), b = dna::phosphate (real, 1, 0, 0.0);
                expectWithinAbsoluteError (std::acos (a.x * b.x + a.y * b.y) * 180.0 / dna::pi, 144.0, 1.0e-9);
                expectWithinAbsoluteError ((a.z - b.z) * dna::phosphateRadius, 0.78, 1.0e-9);
                expect (a.x < 0.0 && b.x > 0.0, "Strand 0, which carries the left input, starts on the left");

                // Distance between the strands along the axis, both ways round.
                const double wayUp = (360.0 - 144.0) / 360.0, wayDown = 144.0 / 360.0;
                expectGreaterThan (wayUp / wayDown, 1.4);
            }

            beginTest ("The continuous strand runs through the phosphates");
            {
                for (int strand = 0; strand < 2; ++strand)
                    for (int pair = -9; pair < 9; ++pair)
                    {
                        const auto p = dna::phosphate (real, strand, pair, 0.77);
                        const auto q = dna::strandAtHeight (real, strand, p.z, 0.77);
                        expectWithinAbsoluteError (std::hypot (p.x - q.x, p.y - q.y), 0.0, 1.0e-9);
                    }
            }

            beginTest ("Its diffraction pattern has the gap of the real one, and a symmetric helix does not");
            {
                // The fourth layer line is missing in photographs of B-DNA; that
                // is how the offset between the strands was found.
                const double fourth = layerLine (real, 4), third = layerLine (real, 3), fifth = layerLine (real, 5);
                logMessage ("  layer lines 3, 4, 5: " + juce::String (third, 4) + ", " + juce::String (fourth, 4) + ", " + juce::String (fifth, 4));
                expectLessThan (fourth, 0.1 * third);
                expectLessThan (fourth, 0.1 * fifth);

                auto symmetric = real;
                symmetric.strandAngle = 180.0;
                expectGreaterThan (layerLine (symmetric, 4), 5.0 * fourth);
            }
        }
    };

    static DnaGeometryTests dnaGeometryTests;
}
