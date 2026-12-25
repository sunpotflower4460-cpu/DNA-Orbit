#include <juce_core/juce_core.h>
#include <complex>
#include "EngineRig.h"

using namespace dnaorbit::dsp;
using Parameters = EngineRig::Parameters;

namespace
{
    constexpr double sr = 48000.0;

    float largestDifference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        float worst = 0.0f;
        for (int channel = 0; channel < 2; ++channel)
            for (int n = 0; n < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++n)
                worst = juce::jmax (worst, std::abs (a.getSample (channel, n) - b.getSample (channel, n)));
        return worst;
    }

    bool isFinite (const juce::AudioBuffer<float>& b)
    {
        for (int channel = 0; channel < 2; ++channel)
            for (int n = 0; n < b.getNumSamples(); ++n)
                if (! std::isfinite (b.getSample (channel, n)))
                    return false;
        return true;
    }

    /**
     * Largest second difference of a 100 Hz sine's output while `change` is
     * applied half-way. A click of height h shows up as about h; the sine by
     * itself contributes about 1e-4.
     */
    float roughnessAcross (Parameters p, const std::function<void (Parameters&, int block)>& change)
    {
        EngineRig rig (p);
        const auto tone = EngineRig::sine (100.0, 0.5f);
        float previous[2] {}, beforeThat[2] {}, worst = 0.0f;
        for (int block = 0; block < 100; ++block)
        {
            change (rig.parameters, block);
            rig.block (tone);
            for (int channel = 0; channel < 2; ++channel)
                for (int n = 0; n < rig.blockSize; ++n)
                {
                    const float x = rig.buffer.getSample (channel, n);
                    if (block > 10)
                        worst = juce::jmax (worst, std::abs (x - 2.0f * previous[channel] + beforeThat[channel]));
                    beforeThat[channel] = previous[channel];
                    previous[channel] = x;
                }
        }
        return worst;
    }

    class EngineTests : public juce::UnitTest
    {
    public:
        using Part = void (EngineTests::*)();

        /** One instance per part, so that the slow ones can run side by side. */
        EngineTests (const char* testName, Part partToRun) : juce::UnitTest (testName, "DNAOrbit"), part (partToRun) {}

        void runTest() override { (this->*part)(); }

        void robustness()
        {
            beginTest ("process() before prepare() does nothing");
            {
                HelixEngine engine;
                juce::AudioBuffer<float> buffer (2, 64);
                buffer.clear();
                buffer.setSample (0, 3, 0.5f);
                engine.process (buffer, 2);
                expectEquals (buffer.getSample (0, 3), 0.5f);
            }

            beginTest ("Runs at every sample rate and block size, and stays finite and bounded");
            {
                for (const double rate : { 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 192000.0, 384000.0 })
                    for (const int blockSize : { 1, 17, 64, 1024 })
                    {
                        EngineRig rig ({}, blockSize, rate);
                        const auto out = rig.run (blockSize == 1 ? 0.02 : 0.15, EngineRig::noise (0.5f, false));
                        expect (isFinite (out) && out.getMagnitude (0, out.getNumSamples()) < 4.0f);
                    }
            }

            beginTest ("Every parameter at its extremes, and beyond, gives finite and bounded output");
            {
                juce::Random random { 11 };
                const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
                Parameters p;
                EngineRig rig (p, 256);
                for (int i = 0; i < 300; ++i)
                {
                    const auto pick = [&] (std::initializer_list<double> values) { return *(values.begin() + random.nextInt ((int) values.size())); };
                    auto& q = rig.parameters;
                    auto& g = q.geometry;
                    q.rateHz = (float) pick ({ 0.0, 0.02, 4.0, 20.0, 1.0e6, nan, inf });
                    q.forwards = random.nextBool();
                    g.radius = pick ({ 0.0, 0.3, 1.0, 4.0, 1.0e9, nan });
                    g.trailTurns = pick ({ 0.0, 0.25, 1.0, 6.0, inf });
                    g.shape.pairsPerTurn = pick ({ 0.0, 7.0, 10.5, 14.0, nan });
                    g.shape.rise = pick ({ 0.0, 2.0, 5.0, -1.0 });
                    g.shape.strandAngle = pick ({ 90.0, 144.0, 180.0, nan });
                    g.speedRatio = pick ({ 0.0, 0.5, 3.0, nan });
                    g.entryTurns = pick ({ 0.0, 3.0, -5.0, inf });
                    g.headRadius = pick ({ 0.0, 0.065, 0.11, 10.0 });
                    g.head = pick ({ 0.0, 0.5, 1.0, nan });
                    q.outputDb = (float) pick ({ -12.0, 0.0, 6.0, nan });
                    q.phaseMode = random.nextInt (5) - 1;
                    q.startPhaseDeg = (float) pick ({ 0.0, 90.0, nan });
                    q.hostIsPlaying = random.nextBool();
                    q.hostPpqPosition = pick ({ 0.0, 1.0e7, -3.0, nan });
                    q.hostBeatsPerSecond = pick ({ 0.0, 2.0, inf });
                    q.hostCycleBeats = pick ({ 0.0, 0.5, 4.0, nan });
                    const auto out = rig.run (0.02, EngineRig::noise (0.5f, false));
                    if (! isFinite (out) || out.getMagnitude (0, out.getNumSamples()) > 20.0f)
                    {
                        expect (false, "step " + juce::String (i));
                        break;
                    }
                }
                rig.parameters = p;
                rig.run (2.0, EngineRig::silence());
                const auto after = rig.run (0.2, EngineRig::sine (300.0));
                expect (after.getMagnitude (0, after.getNumSamples()) > 0.1f, "Still works afterwards");
            }

            beginTest ("One corrupt sample does not silence or poison the plugin");
            {
                for (const float bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1.0e30f })
                {
                    EngineRig rig ({});
                    const auto tone = EngineRig::sine (400.0, 0.25f);
                    rig.run (0.1, tone);
                    const int when = rig.position + 100;
                    rig.run (0.1, [&] (int channel, int n) { return channel == 0 && n == when ? bad : tone (channel, n); });
                    const auto after = rig.run (0.5, tone);
                    const float peak = after.getMagnitude (0, after.getNumSamples());
                    expect (isFinite (after) && peak > 0.1f && peak < 1.0f, "peak " + juce::String (peak));
                }
            }

            beginTest ("The output does not depend on the block size");
            {
                Parameters p;
                p.rateHz = 3.0f;
                p.geometry.trailTurns = 2.0;
                const auto render = [&] (int blockSize) { return EngineRig (p, blockSize).run (0.6, EngineRig::noise (0.4f, false)); };
                const auto reference = render (512);
                for (const int blockSize : { 1, 37, 4096 })
                    expectLessThan (largestDifference (reference, render (blockSize)), 5.0e-6f, "block size " + juce::String (blockSize)); // rounding
            }

            beginTest ("The input's channels travel on different strands, and a mono input on both");
            {
                EngineRig rig ({});
                const auto left = rig.run (0.3, [tone = EngineRig::sine (300.0)] (int channel, int n) { return channel == 0 ? tone (0, n) : 0.0f; });
                auto state = rig.engine.getVisualState();
                expect (state.strandLevel[0] > 0.1f && juce::exactlyEqual (state.strandLevel[1], 0.0f));

                HelixEngine mono, stereo;
                juce::AudioBuffer<float> a (2, 480), b (2, 480);
                for (auto* engine : { &mono, &stereo })
                {
                    engine->prepare (sr, 480, 2);
                    engine->primeParameters ({});
                }
                const auto tone = EngineRig::sine (500.0);
                for (int block = 0; block < 10; ++block)
                {
                    for (int n = 0; n < 480; ++n)
                    {
                        a.setSample (0, n, tone (0, block * 480 + n));
                        a.setSample (1, n, 9.0f); // whatever the host left there
                        b.setSample (0, n, tone (0, block * 480 + n));
                        b.setSample (1, n, tone (0, block * 480 + n));
                    }
                    mono.process (a, 1);
                    stereo.process (b, 2);
                    expectEquals (largestDifference (a, b), 0.0f);
                }
            }

            beginTest ("After priming, the sound is there at once");
            {
                EngineRig rig ({});
                const auto out = rig.run (0.03, EngineRig::sine (1000.0));
                expectGreaterThan (out.getMagnitude (0, 480), 0.1f);
            }
        }

        void changes()
        {
            beginTest ("The reported tail covers what is left after the input stops");
            {
                std::vector<HelixPropagation::Geometry> cases (6);
                cases[1].trailTurns = 6.0;
                cases[2].radius = 4.0;
                cases[2].trailTurns = 6.0;
                cases[3].entryTurns = 3.0;
                cases[3].trailTurns = 6.0;
                cases[3].radius = 4.0;
                cases[4].radius = 0.3;
                cases[5].speedRatio = 0.5;
                cases[5].trailTurns = 4.0;
                for (const auto& g : cases)
                    for (const double rate : { 44100.0, 96000.0 })
                    {
                        Parameters p;
                        p.geometry = g;
                        p.autoGain = false;
                        EngineRig rig (p, 256, rate);
                        rig.run (1.5, EngineRig::noise (0.5f, false));
                        const auto tail = rig.run (1.6, EngineRig::silence());
                        int last = 0;
                        for (int channel = 0; channel < 2; ++channel)
                            for (int n = 0; n < tail.getNumSamples(); ++n)
                                if (std::abs (tail.getSample (channel, n)) > 0.5e-3f)
                                    last = juce::jmax (last, n);
                        const double reported = HelixPropagation::tailSeconds (g);
                        logMessage ("  measured " + juce::String (1000.0 * last / rate, 1) + " ms, reported " + juce::String (1000.0 * reported, 1) + " ms");
                        expectLessThan (last / rate, reported);
                    }
            }

            beginTest ("No change of the geometry clicks");
            {
                const float steady = roughnessAcross ({}, [] (auto&, int) {});
                const std::pair<const char*, std::function<void (HelixPropagation::Geometry&)>> changes[] = {
                    { "size", [] (auto& g) { g.radius = 3.0; } },
                    { "trail", [] (auto& g) { g.trailTurns = 5.0; } },
                    { "angle", [] (auto& g) { g.shape.strandAngle = 180.0; } },
                    { "pairs", [] (auto& g) { g.shape.pairsPerTurn = 7.0; } },
                    { "rise", [] (auto& g) { g.shape.rise = 5.0; } },
                    { "hand", [] (auto& g) { g.shape.rightHanded = false; } },
                    { "speed", [] (auto& g) { g.speedRatio = 0.5; } },
                    { "entry", [] (auto& g) { g.entryTurns = 2.0; g.trailTurns = 3.0; } },
                    { "direction", [] (auto& g) { g.readingDirection = false; } },
                    { "tunnel", [] (auto& g) { g.tunnel = true; } },
                    { "head", [] (auto& g) { g.head = 0.0; g.headRadius = 0.11; } },
                };
                for (const auto& [label, change] : changes)
                    expectLessThan (roughnessAcross ({}, [&] (auto& p, int block) { if (block >= 50) change (p.geometry); }),
                                    steady + 1.0e-3f, label);

                // Dragging: a new size in every block.
                expectLessThan (roughnessAcross ({}, [] (auto& p, int block) { p.geometry.radius = 1.0 + 0.02 * juce::jlimit (0, 60, block - 20); }),
                                steady + 1.0e-3f, "dragging");
                expectLessThan (roughnessAcross ({}, [] (auto& p, int block) { p.forwards = block < 50; p.autoGain = block < 70; }),
                                steady + 1.0e-3f, "turning around");
            }

            beginTest ("Changing the size never sweeps the pitch");
            {
                // Resizing in place would sweep the delays and transpose the
                // sound; the crossfade must leave nothing between 1 kHz and 600 Hz.
                EngineRig rig ({}, 64);
                rig.parameters.rateHz = 0.0f;
                const auto tone = EngineRig::sine (1000.0, 0.5f);
                rig.run (0.5, tone);
                rig.parameters.geometry.radius = 3.0;
                const auto out = rig.run (0.08, tone);
                std::complex<double> off, on;
                const int length = out.getNumSamples();
                for (int n = 0; n < length; ++n)
                {
                    const double y = out.getSample (0, n) * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * n / length));
                    off += y * std::polar (1.0, -juce::MathConstants<double>::twoPi * 600.0 * n / sr);
                    on  += y * std::polar (1.0, -juce::MathConstants<double>::twoPi * 1000.0 * n / sr);
                }
                const double leak = 20.0 * std::log10 (std::abs (off) / std::abs (on));
                logMessage ("  leak at 600 Hz: " + juce::String (leak, 1) + " dB");
                expectLessThan (leak, -40.0);
            }
        }

        void transport()
        {
            beginTest ("Free running covers one turn per 1/rate, in either direction, and ignores the host");
            {
                for (const bool forwards : { true, false })
                {
                    Parameters p;
                    p.rateHz = 0.5f;
                    p.forwards = forwards;
                    p.hostIsPlaying = true;
                    p.hostPpqPosition = 123.4;
                    EngineRig rig (p);
                    rig.run (3.0, EngineRig::silence());
                    expectWithinAbsoluteError (rig.turns(), forwards ? 1.5 : -1.5, 1.0e-3);
                }
            }

            beginTest ("Retrigger goes to the start position when playback starts, and only then");
            {
                Parameters p;
                p.rateHz = 0.0f;
                p.phaseMode = 1;
                p.startPhaseDeg = 90.0f;
                EngineRig rig (p);
                rig.run (0.05, EngineRig::silence());
                expectWithinAbsoluteError (rig.turns(), 0.0, 1.0e-6);
                rig.parameters.hostIsPlaying = true;
                rig.run (0.05, EngineRig::silence());
                expectWithinAbsoluteError (rig.turns(), 0.25, 1.0e-6);
                rig.parameters.rateHz = 1.0f;
                rig.run (0.5, EngineRig::silence());
                const double onward = rig.turns();
                expectGreaterThan (onward, 0.6);
                rig.run (0.1, EngineRig::silence());
                expectGreaterThan (rig.turns(), onward, "Staying in play must not retrigger");
            }

            beginTest ("Host Lock follows the song position at any block size, in both directions, after a jump too");
            {
                for (const bool forwards : { true, false })
                    for (const int blockSize : { 32, 512, 4096, 8192 })
                    {
                        Parameters p;
                        p.phaseMode = 2;
                        p.forwards = forwards;
                        p.startPhaseDeg = 45.0f;
                        p.hostIsPlaying = true;
                        p.hostBeatsPerSecond = 2.0;
                        p.rateHz = 0.5f;
                        EngineRig rig (p, blockSize);
                        double ppq = 0.7, worst = 0.0;
                        for (int block = 0; block * blockSize < (int) (4.0 * sr); ++block)
                        {
                            if (block == (int) (2.0 * sr / blockSize))
                                ppq += 9.3; // the user moves the playhead
                            rig.parameters.hostPpqPosition = ppq;
                            rig.block (EngineRig::sine (200.0));
                            ppq += 2.0 * blockSize / sr;
                            const double time = std::fmod (block * blockSize / sr, 2.0);
                            if (time > 1.0 && time < 1.7)
                                worst = juce::jmax (worst, std::abs (rig.turns() - (forwards ? 1.0 : -1.0) * (ppq / 4.0 - 0.125)));
                        }
                        expectLessThan (worst, 5.0e-4, "block size " + juce::String (blockSize));
                    }
            }

            beginTest ("Host Lock: every bounce is identical, wherever the listener was idling before");
            {
                Parameters p;
                p.phaseMode = 2;
                p.hostBeatsPerSecond = 2.0;
                const auto bounce = [&] (double idleSeconds)
                {
                    EngineRig rig (p);
                    rig.run (idleSeconds, EngineRig::silence());
                    rig.position = 0;
                    rig.parameters.hostIsPlaying = true;
                    juce::AudioBuffer<float> result (2, 200 * 480);
                    for (int block = 0; block < 200; ++block)
                    {
                        rig.parameters.hostPpqPosition = 16.0 + block * 480 / sr * 2.0;
                        rig.block (EngineRig::noise (0.3f, false));
                        for (int channel = 0; channel < 2; ++channel)
                            result.copyFrom (channel, block * 480, rig.buffer, channel, 0, 480);
                    }
                    return result;
                };
                expectLessThan (largestDifference (bounce (0.1), bounce (1.234)), 1.0e-5f);
            }

            beginTest ("Host Lock runs freely when the host reports no position");
            {
                Parameters p;
                p.phaseMode = 2;
                p.hostIsPlaying = true;
                p.hostHasPpq = false;
                p.rateHz = 1.0f;
                EngineRig rig (p);
                rig.run (0.25, EngineRig::silence());
                expectWithinAbsoluteError (rig.turns(), 0.25, 0.01);
            }

            beginTest ("Transport jumps never click, even during another crossfade");
            {
                Parameters p;
                p.phaseMode = 2;
                p.hostIsPlaying = true;
                p.hostBeatsPerSecond = 2.0;
                const auto follow = [] (Parameters& q, int block) { q.hostPpqPosition = block * 0.02; };
                const float steady = roughnessAcross (p, follow);
                expectLessThan (roughnessAcross (p, [&] (auto& q, int block) { follow (q, block); if (block >= 50) q.hostPpqPosition += 1.7; }),
                                steady + 1.0e-3f);
                expectLessThan (roughnessAcross (p, [&] (auto& q, int block)
                                {
                                    q.geometry.radius = block < 50 ? 1.0 : 2.5;
                                    q.hostIsPlaying = block >= 51;
                                    q.hostPpqPosition = 1.3 + juce::jmax (0, block - 51) * 0.02;
                                }),
                                steady + 1.0e-3f);
            }
        }

        void output()
        {
            beginTest ("Bypass fades to exactly the input and back, without a click, and nothing stops underneath");
            {
                Parameters p;
                p.outputDb = 6.0f;
                p.rateHz = 1.0f;
                EngineRig rig (p);
                const auto noise = EngineRig::noise (0.3f, false);
                rig.run (0.2, noise);
                expectGreaterThan (largestDifference (rig.buffer, rig.input), 0.05f);
                rig.parameters.softBypass = true;
                rig.run (0.05, noise);
                const double before = rig.turns();
                rig.run (0.1, noise);
                expectLessThan (largestDifference (rig.buffer, rig.input), 1.0e-6f);
                expectWithinAbsoluteError (rig.turns() - before, 0.1, 1.0e-3);
                rig.parameters.softBypass = false;
                rig.run (0.05, noise);
                expectGreaterThan (largestDifference (rig.buffer, rig.input), 0.05f);

                const float steady = roughnessAcross ({}, [] (auto&, int) {});
                expectLessThan (roughnessAcross ({}, [] (auto& q, int block) { q.softBypass = block >= 50; }), steady + 1.0e-3f);
            }

            beginTest ("Mono Preview folds down what is being heard, bypassed or not, and back");
            {
                for (const bool bypassed : { false, true })
                {
                    Parameters p;
                    p.softBypass = bypassed;
                    EngineRig rig (p);
                    const auto noise = EngineRig::noise (0.3f, false);
                    const auto sideOf = [&rig]
                    {
                        float worst = 0.0f;
                        for (int n = 0; n < rig.blockSize; ++n)
                            worst = juce::jmax (worst, std::abs (rig.buffer.getSample (0, n) - rig.buffer.getSample (1, n)));
                        return worst;
                    };
                    rig.run (0.2, noise);
                    expectGreaterThan (sideOf(), 0.05f);
                    rig.parameters.monoPreview = true;
                    rig.run (0.1, noise);
                    expectLessThan (sideOf(), 1.0e-6f);
                    if (bypassed)
                        for (int n = 0; n < rig.blockSize; ++n)
                            expectWithinAbsoluteError (rig.buffer.getSample (0, n), 0.5f * (rig.input.getSample (0, n) + rig.input.getSample (1, n)), 1.0e-6f);
                    rig.parameters.monoPreview = false;
                    rig.run (0.1, noise);
                    expectGreaterThan (sideOf(), 0.05f);
                }
                const float steady = roughnessAcross ({}, [] (auto&, int) {});
                expectLessThan (roughnessAcross ({}, [] (auto& q, int block) { q.monoPreview = block >= 50; }), steady + 1.0e-3f);
            }

            beginTest ("Output is a plain trim");
            {
                Parameters p, louder;
                louder.outputDb = 6.0f;
                const auto a = EngineRig (p).run (0.2, EngineRig::noise (0.2f, false)), b = EngineRig (louder).run (0.2, EngineRig::noise (0.2f, false));
                expectWithinAbsoluteError (juce::Decibels::gainToDecibels (b.getRMSLevel (0, 0, b.getNumSamples()) / a.getRMSLevel (0, 0, a.getNumSamples())), 6.0f, 0.01f);
            }

            beginTest ("The meters read what they say");
            {
                Parameters p;
                p.softBypass = true; // the output is then known exactly
                const auto tone = EngineRig::sine (500.0, 0.4f);
                const auto correlationOf = [&] (float left, float right)
                {
                    EngineRig rig (p);
                    rig.run (1.0, [&] (int channel, int n) { return tone (0, n) * (channel == 0 ? left : right); });
                    return rig.engine.getVisualState().correlation;
                };
                expectWithinAbsoluteError (correlationOf (1.0f, 0.5f), 1.0f, 1.0e-3f);
                expectWithinAbsoluteError (correlationOf (1.0f, -1.0f), -1.0f, 1.0e-3f);

                EngineRig rig (p);
                rig.run (0.5, [&] (int channel, int n) { return tone (0, n) * (channel == 0 ? 1.0f : 0.5f); });
                const auto state = rig.engine.getVisualState();
                expectWithinAbsoluteError (state.strandLevel[0], 0.4f / std::sqrt (2.0f), 1.0e-3f);
                expectWithinAbsoluteError (state.strandLevel[1], 0.2f / std::sqrt (2.0f), 1.0e-3f);
                const auto peaks = rig.engine.takeOutputPeaks();
                expectWithinAbsoluteError (peaks.left, 0.4f, 1.0e-3f);
                expectWithinAbsoluteError (peaks.right, 0.2f, 1.0e-3f);
                expectEquals (rig.engine.takeOutputPeaks().left, 0.0f);
                rig.run (2.0, EngineRig::silence());
                expectEquals (rig.engine.getVisualState().outputRms, 0.0f);
            }
        }

    private:
        Part part;
    };

    static EngineTests robustnessTests { "EngineRobustness", &EngineTests::robustness };
    static EngineTests changeTests     { "EngineChanges",    &EngineTests::changes };
    static EngineTests transportTests  { "EngineTransport",  &EngineTests::transport };
    static EngineTests outputTests     { "EngineOutput",     &EngineTests::output };
}
