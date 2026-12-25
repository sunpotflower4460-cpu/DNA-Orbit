#include <juce_core/juce_core.h>
#include <complex>
#include "EngineRig.h"
#include "dsp/HelixPropagation.h"

using namespace dnaorbit;
using dsp::HeadModel;
using dsp::HelixPropagation;
using Geometry = HelixPropagation::Geometry;

namespace
{
    constexpr double sr = 48000.0;
    constexpr double c = HeadModel::speedOfSound;
    constexpr double pi = dna::pi;

    /** A head too small to matter, so that both ears are at the centre. */
    Geometry withoutHead()
    {
        Geometry g;
        g.head = 0.0;
        g.headRadius = 1.0e-6;
        return g;
    }

    double levelDb (double gain) { return 20.0 * std::log10 (gain); }

    /** Output spectrum over input, for an impulse on one strand, while standing still. */
    std::array<std::vector<std::complex<double>>, 2> response (const Geometry& g, int strand, const std::vector<double>& frequencies)
    {
        constexpr int interval = 64, length = 64 * 256;
        HelixPropagation propagation;
        propagation.prepare (sr, interval);
        propagation.setGeometry (g, true);
        propagation.jumpTo (0.37, true);

        std::array<std::vector<std::complex<double>>, 2> result;
        for (auto& r : result)
            r.resize (frequencies.size());
        std::vector<float> in (interval), none (interval), l (interval), r (interval);
        for (int i = 0; i < 2; ++i) // level matching ramps to off
        {
            propagation.beginInterval (0.0, 0.0, 0.0f);
            propagation.render (none.data(), none.data(), l.data(), r.data(), interval);
        }
        for (int start = 0; start < length; start += interval)
        {
            in[0] = start == 0 ? 1.0f : 0.0f;
            propagation.beginInterval (0.0, 0.0, 0.0f);
            propagation.render (strand == 0 ? in.data() : none.data(), strand == 0 ? none.data() : in.data(), l.data(), r.data(), interval);
            for (std::size_t f = 0; f < frequencies.size(); ++f)
                for (int n = 0; n < interval; ++n)
                {
                    const auto turn = std::polar (1.0, -dna::twoPi * frequencies[f] * (start + n) / sr);
                    result[0][f] += (double) l[(std::size_t) n] * turn;
                    result[1][f] += (double) r[(std::size_t) n] * turn;
                }
        }
        return result;
    }

    /** The same from the theory: a sum over arrivals. */
    std::complex<double> expected (const Geometry& g, int strand, int ear, double frequency)
    {
        std::complex<double> sum;
        for (int pair = -200; pair <= 200; ++pair)
        {
            const auto a = HelixPropagation::arrivals (g, strand, pair, 0.37, 0.0)[(std::size_t) ear];
            sum += std::polar (a.gain, -dna::twoPi * frequency * a.seconds);
        }
        return sum;
    }

    double rms (const juce::AudioBuffer<float>& b, int channel, int from, int count)
    {
        double sum = 0.0;
        for (int n = 0; n < count; ++n)
            sum += juce::square ((double) b.getSample (channel, from + n));
        return std::sqrt (sum / count);
    }

    class PropagationTests : public juce::UnitTest
    {
    public:
        PropagationTests() : juce::UnitTest ("Propagation", "DNAOrbit") {}

        void runTest() override
        {
            beginTest ("Every phosphate is heard after its way along the strand and through the air, 1/distance as loud");
            {
                for (const bool reading : { true, false })
                    for (int strand = 0; strand < 2; ++strand)
                    {
                        auto g = withoutHead();
                        g.readingDirection = reading;
                        g.trailTurns = 3.0;
                        g.radius = 1.5;
                        const double pitch = g.shape.pitch() * g.radius;
                        int checked = 0;
                        for (int pair = -25; pair <= 25; ++pair)
                        {
                            const auto a = HelixPropagation::arrivals (g, strand, pair, 0.0, 0.0)[0];
                            const double z = dna::phosphate (g.shape, strand, pair, 0.0).z * g.radius;
                            const double run = ((strand == 0) == reading ? 1.0 : -1.0) * z; // the strands carry in opposite directions
                            if (run < -pitch / 10.5)
                                expectEquals (a.gain, 0.0, "Nothing sounds that the sound has not reached");
                            if (run < pitch / 10.5 || run > 2.0 * pitch)
                                continue;
                            const double along = run / pitch * std::hypot (dna::twoPi * g.radius, pitch), air = std::hypot (g.radius, z);
                            expectWithinAbsoluteError (a.seconds, along / (g.speedRatio * c) + air / c, 1.0e-6);
                            expectWithinAbsoluteError (levelDb (a.gain), levelDb (g.radius / air) - 60.0 * run / (3.0 * pitch), 0.05);
                            ++checked;
                        }
                        expectGreaterThan (checked, 15);
                    }
            }

            beginTest ("What comes out is the sum of those arrivals");
            {
                const std::vector<double> frequencies { 150.0, 430.0, 1000.0, 2700.0, 6000.0, 11000.0 };
                auto far = withoutHead(), tunnel = withoutHead();
                far.entryTurns = 1.2;
                far.trailTurns = 2.5;
                tunnel.headRadius = HeadModel::averageRadius;
                tunnel.shape.rightHanded = false;
                for (const auto& g : { withoutHead(), far, tunnel })
                    for (int strand = 0; strand < 2; ++strand)
                    {
                        const auto measured = response (g, strand, frequencies);
                        double wrong = 0.0, all = 0.0;
                        for (std::size_t f = 0; f < frequencies.size(); ++f)
                        {
                            const auto l = expected (g, strand, 0, frequencies[f]), r = expected (g, strand, 1, frequencies[f]);
                            // Only the overall delay is free; between the ears it cancels.
                            wrong += juce::square (std::abs (measured[0][f]) - std::abs (l)) + juce::square (std::abs (measured[1][f]) - std::abs (r))
                                   + std::norm (measured[0][f] * std::conj (measured[1][f]) - l * std::conj (r));
                            all += std::norm (l) + std::norm (r) + std::norm (l * std::conj (r));
                        }
                        const double error = 10.0 * std::log10 (wrong / all);
                        logMessage ("  error " + juce::String (error, 1) + " dB");
                        expectLessThan (error, -50.0);
                    }
            }

            beginTest ("Moving shifts the pitch as it does for real sources");
            {
                // The strand's signal chases a phosphate the listener is moving
                // towards or away from (ratio on / (on - v)), and the DNA passes
                // through the listener's air like any moving source (c / (c - v)).
                const auto g = withoutHead();
                const double pitch = g.shape.pitch() * g.radius, turnsPerSecond = 0.5, speed = turnsPerSecond * pitch;
                const double onStrand = g.speedRatio * c / g.shape.strandLengthPerHeight();
                constexpr double dt = 1.0e-3;
                double shifted = 0.0;
                for (int strand = 0; strand < 2; ++strand)
                    for (int pair = -6; pair <= 6; ++pair)
                    {
                        const auto a = HelixPropagation::arrivals (g, strand, pair, 0.0, turnsPerSecond)[0];
                        const auto b = HelixPropagation::arrivals (g, strand, pair, turnsPerSecond * dt, turnsPerSecond)[0];
                        const double z = dna::phosphate (g.shape, strand, pair, 0.0).z * g.radius;
                        const double direction = strand == 0 ? 1.0 : -1.0;
                        if (direction * z < pitch / 10.5 || a.gain < 1.0e-3)
                            continue;
                        const double rate = (b.seconds - a.seconds) / dt;
                        double then = z; // where it was when what is heard now left it
                        for (int i = 0; i < 20; ++i)
                            then = z + speed * std::hypot (g.radius, then) / c;
                        const double ratio = onStrand / (onStrand - direction * speed)
                                           / (1.0 - speed * then / std::hypot (g.radius, then) / c);
                        expectWithinAbsoluteError (rate, 1.0 - ratio, 2.0e-5);
                        shifted = juce::jmax (shifted, std::abs (rate));
                    }
                expectGreaterThan (shifted, 0.01);
            }

            beginTest ("With either groove facing the listener the two ears hear mirror images");
            {
                // DNA has a two-fold axis through each base pair. Upright, facing
                // it, swapping the strands and the ears changes nothing.
                Geometry g;
                g.shape.pairsPerTurn = 10.0; // so that half a turn ends on a pair
                for (const int half : { 0, 1 })
                    for (int pair = -8; pair <= 18; ++pair)
                    {
                        const double turns = 0.5 * half;
                        const int partner = 10 * half - pair;
                        const auto a = HelixPropagation::arrivals (g, 0, pair, turns, 0.0), b = HelixPropagation::arrivals (g, 1, partner, turns, 0.0);
                        expectWithinAbsoluteError (a[0].seconds, b[1].seconds, 1.0e-9);
                        expectWithinAbsoluteError (a[0].gain, b[1].gain, 1.0e-9);
                        expectWithinAbsoluteError (std::remainder (a[0].azimuth - b[1].azimuth, 2.0 * pi), 0.0, 1.0e-9);
                        expectWithinAbsoluteError (a[0].elevation, -b[1].elevation, 1.0e-9);
                    }
            }

            beginTest ("The way around the head is that around a sphere");
            {
                constexpr double a = HeadModel::averageRadius;
                // Far away and from the side, the difference is a (pi/2 + 1).
                const double side = HeadModel::pathToEar (100.0, 100.0, 0, a) - HeadModel::pathToEar (100.0, 100.0, 1, a);
                expectWithinAbsoluteError (side, a * (0.5 * pi + 1.0), 1.0e-3);
                expectWithinAbsoluteError (HeadModel::pathToEar (0.0, 2.0, 0, a), HeadModel::pathToEar (0.0, 2.0, 1, a), 1.0e-12);
            }

            beginTest ("The measured head shadows the far ear, and more so in the treble");
            {
                HeadModel head;
                head.prepare (sr);
                const auto gainAt = [&] (double azimuthDegrees, double frequency)
                {
                    std::array<float, (std::size_t) HeadModel::numBasis> weights;
                    head.weights (azimuthDegrees * pi / 180.0, 0.0, weights.data());
                    std::complex<double> sum;
                    for (int k = 0; k < HeadModel::numBasis; ++k)
                        for (int t = 0; t < head.numTaps(); ++t)
                            sum += (double) (weights[(std::size_t) k] * head.basisFilter (k)[t]) * std::polar (1.0, -dna::twoPi * frequency * t / sr);
                    return levelDb (std::abs (sum));
                };
                const double low = gainAt (90.0, 250.0) - gainAt (-90.0, 250.0), high = gainAt (90.0, 6000.0) - gainAt (-90.0, 6000.0);
                logMessage ("  near ear over far ear: " + juce::String (low, 1) + " dB at 250 Hz, " + juce::String (high, 1) + " dB at 6 kHz");
                expect (low > 0.0 && low < 6.0);
                expectGreaterThan (high, 10.0);
            }

            beginTest ("The strands open and close twice per turn, and neither side wins");
            {
                // Each strand by itself, so that what is measured is where it is heard.
                EngineRig::Parameters p;
                p.rateHz = 1.0f / 3.0f;
                p.autoGain = false;
                std::array<juce::AudioBuffer<float>, 2> strands;
                for (int s = 0; s < 2; ++s)
                    strands[(std::size_t) s] = EngineRig (p).run (6.5, [noise = EngineRig::noise (0.2f, true), s] (int channel, int n)
                                                                       { return channel == s ? noise (0, n) : 0.0f; });
                constexpr int steps = 48, step = (int) (3.0 * sr) / steps;
                std::vector<double> opening;
                double bias = 0.0;
                for (int i = 0; i < steps; ++i)
                {
                    std::array<double, 2> side;
                    for (std::size_t s = 0; s < 2; ++s)
                        side[s] = levelDb (rms (strands[s], 1, (int) (3.0 * sr) + i * step, step) / rms (strands[s], 0, (int) (3.0 * sr) + i * step, step));
                    opening.push_back (0.5 * (side[1] - side[0]));
                    bias += 0.5 * (side[1] + side[0]) / steps;
                }
                int crossings = 0;
                for (std::size_t i = 0; i < opening.size(); ++i)
                    crossings += (opening[i] > 0.0) != (opening[(i + 1) % opening.size()] > 0.0) ? 1 : 0;
                const double widest = *std::max_element (opening.begin(), opening.end()), other = *std::min_element (opening.begin(), opening.end());
                logMessage ("  opening " + juce::String (other, 1) + " .. " + juce::String (widest, 1) + " dB, bias " + juce::String (bias, 2) + " dB");
                expectEquals (crossings, 2, "Closed twice per turn");
                expectGreaterThan (widest, 4.0);
                expectLessThan (other, -4.0);
                expectLessThan (std::abs (bias), 0.5);
            }

            beginTest ("Level matching holds for music-like sound across all geometries");
            {
                // Pink noise (Paul Kellet's filter) without the lowest bass, mostly
                // shared by the channels.
                constexpr int length = 1 << 17;
                std::array<std::vector<float>, 3> pink;
                juce::Random random { 5 };
                for (auto& samples : pink)
                {
                    double b0 = 0.0, b1 = 0.0, b2 = 0.0, low = 0.0, lower = 0.0;
                    for (int n = 0; n < length; ++n)
                    {
                        const double white = random.nextDouble() * 2.0 - 1.0;
                        b0 = 0.99765 * b0 + white * 0.0990460;
                        b1 = 0.96300 * b1 + white * 0.2965164;
                        b2 = 0.57000 * b2 + white * 1.0526913;
                        double x = 0.05 * (b0 + b1 + b2 + white * 0.1848);
                        x -= low += 0.0075 * (x - low); // 60 Hz
                        x -= lower += 0.0075 * (x - lower);
                        samples.push_back ((float) x);
                    }
                }
                const auto music = [&pink] (int channel, int n)
                {
                    const auto i = (std::size_t) (n % length);
                    return pink[2][i] + 0.65f * pink[(std::size_t) channel][i];
                };
                std::vector<std::pair<juce::String, Geometry>> cases { { "real", {} } };
                const auto add = [&] (const char* label, auto change) { Geometry g; change (g); cases.push_back ({ label, g }); };
                add ("small", [] (auto& g) { g.radius = 0.3; });
                add ("large", [] (auto& g) { g.radius = 4.0; });
                add ("short trail", [] (auto& g) { g.trailTurns = 0.25; });
                add ("long trail", [] (auto& g) { g.trailTurns = 6.0; });
                add ("entry 3", [] (auto& g) { g.entryTurns = 3.0; g.trailTurns = 6.0; });
                add ("tunnel", [] (auto& g) { g.tunnel = true; });
                add ("no head", [] (auto& g) { g.head = 0.0; });
                add ("slow strand", [] (auto& g) { g.speedRatio = 0.5; });
                add ("symmetric", [] (auto& g) { g.shape.strandAngle = 180.0; });
                for (const auto& [label, g] : cases)
                {
                    EngineRig::Parameters p;
                    p.rateHz = 1.0f;
                    p.geometry = g;
                    EngineRig rig (p, 512);
                    rig.run (0.5, music);
                    double in = 0.0, out = 0.0;
                    for (int i = 0; i < (int) sr; i += rig.blockSize)
                    {
                        rig.block (music);
                        for (int channel = 0; channel < 2; ++channel)
                        {
                            in += juce::square (rms (rig.input, channel, 0, rig.blockSize));
                            out += juce::square (rms (rig.buffer, channel, 0, rig.blockSize));
                        }
                    }
                    const double gain = 10.0 * std::log10 (out / in);
                    logMessage ("  " + label + ": " + juce::String (gain, 2) + " dB");
                    expect (std::abs (gain) < 1.5, label);
                }
            }
        }
    };

    static PropagationTests propagationTests;
}
