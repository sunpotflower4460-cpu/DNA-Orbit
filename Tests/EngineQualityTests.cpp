#include <juce_core/juce_core.h>
#include <complex>
#include <functional>
#include "dsp/HelixEngine.h"
#include "ui/HelixHistory.h"

using namespace dnaorbit;
using namespace dnaorbit::dsp;

// Properties of the control-rate engine (ADR-016, ADR-017). Every one of these
// failed, or could not be expressed, before that rewrite.
namespace
{
    constexpr double sr = 48000.0;

    HelixEngine::Parameters productDefaults()
    {
        HelixEngine::Parameters p;
        p.stereoPreserve01 = 0.7f;
        p.bassAnchorHz = 120.0f;
        return p;
    }

    /** Runs a mono-compatible sine through the engine and returns out/in in dB, averaged over whole orbits. */
    double sineGainDb (const HelixEngine::Parameters& p, double frequency, double seconds)
    {
        constexpr int blockSize = 512;
        HelixEngine engine;
        engine.prepare (sr, blockSize, 2);
        engine.primeParameters (p);

        juce::AudioBuffer<float> buffer (2, blockSize);
        double phase = 0.0, sumIn = 0.0, sumOut = 0.0;
        const int blocks = (int) (seconds * sr / blockSize);
        for (int block = 0; block < blocks; ++block)
        {
            double in = 0.0;
            for (int n = 0; n < blockSize; ++n)
            {
                const float s = 0.25f * (float) std::sin (phase);
                phase += orbitmath::twoPi * frequency / sr;
                in += 2.0 * (double) s * s;
                buffer.setSample (0, n, s);
                buffer.setSample (1, n, s);
            }
            engine.setParameters (p);
            engine.process (buffer, 2);

            if (block * blockSize < (int) sr) // let auto gain and filters settle
                continue;
            sumIn += in;
            for (int ch = 0; ch < 2; ++ch)
                for (int n = 0; n < blockSize; ++n)
                    sumOut += (double) buffer.getSample (ch, n) * buffer.getSample (ch, n);
        }
        return 10.0 * std::log10 (sumOut / sumIn);
    }

    /**
     * Largest second difference of a 100 Hz sine's output while `change` is
     * applied half-way. A click of height h shows up as about h; the sine by
     * itself contributes about 1e-4.
     */
    float roughnessAcross (HelixEngine::Parameters p, const std::function<void (HelixEngine::Parameters&, int block)>& change)
    {
        constexpr int blockSize = 480;
        HelixEngine engine;
        engine.prepare (sr, blockSize, 2);
        engine.primeParameters (p);

        juce::AudioBuffer<float> buffer (2, blockSize);
        double phase = 0.0;
        float previous[2] {}, beforeThat[2] {}, worst = 0.0f;
        for (int block = 0; block < 100; ++block)
        {
            change (p, block);
            for (int n = 0; n < blockSize; ++n)
            {
                const float s = 0.5f * (float) std::sin (phase);
                phase += orbitmath::twoPi * 100.0 / sr;
                buffer.setSample (0, n, s);
                buffer.setSample (1, n, s);
            }
            engine.setParameters (p);
            engine.process (buffer, 2);

            for (int ch = 0; ch < 2; ++ch)
                for (int n = 0; n < blockSize; ++n)
                {
                    const float x = buffer.getSample (ch, n);
                    if (block > 10)
                        worst = juce::jmax (worst, std::abs (x - 2.0f * previous[ch] + beforeThat[ch]));
                    beforeThat[ch] = previous[ch];
                    previous[ch] = x;
                }
        }
        return worst;
    }

    class EngineQualityTests : public juce::UnitTest
    {
    public:
        EngineQualityTests() : juce::UnitTest ("EngineQuality", "DNAOrbit") {}

        void runTest() override
        {
            beginTest ("Bass Anchor leaves no notch at the crossover at the default settings");
            {
                // The Linkwitz-Riley crossover used before was allpass, not
                // transparent, and so cancelled against Dry: -15.4 dB at 120 Hz.
                for (const double frequency : { 30.0, 60.0, 90.0, 120.0, 160.0, 240.0 })
                {
                    const double gain = sineGainDb (productDefaults(), frequency, 4.0);
                    expect (std::abs (gain) < 2.0,
                            juce::String (frequency) + " Hz: " + juce::String (gain, 2) + " dB");
                }
            }

            beginTest ("Auto Gain's makeup does not boost the anchored bass");
            {
                auto p = productDefaults();
                p.mix01 = 1.0f;
                const double gain = sineGainDb (p, 40.0, 4.0);
                expect (std::abs (gain) < 2.0, juce::String (gain, 2) + " dB at 40 Hz, Mix 100%");
            }

            beginTest ("Host Lock follows the song position at any block size, in both directions");
            {
                for (const bool clockwise : { true, false })
                    for (const int blockSize : { 32, 512, 4096, 8192 })
                    {
                        HelixEngine engine;
                        engine.prepare (sr, blockSize, 2);
                        HelixEngine::Parameters p;
                        p.phaseMode = 2;
                        p.clockwise = clockwise;
                        p.hostIsPlaying = true;
                        p.hostBeatsPerSecond = 2.0;
                        p.rateHz = 0.5f;
                        engine.primeParameters (p);

                        juce::AudioBuffer<float> buffer (2, blockSize);
                        double ppq = 0.7, worst = 0.0;
                        for (int block = 0; block * blockSize < (int) (3.0 * sr); ++block)
                        {
                            buffer.clear();
                            p.hostPpqPosition = ppq;
                            engine.setParameters (p);
                            engine.process (buffer, 2);
                            ppq += 2.0 * blockSize / sr;

                            const double target = (clockwise ? 1.0 : -1.0) * ppq / 4.0 * orbitmath::twoPi;
                            if (block * blockSize > (int) sr)
                                worst = juce::jmax (worst, std::abs (orbitmath::shortestAngleDelta (
                                                               engine.getVisualState().phaseA, target)));
                        }
                        expectLessThan (worst, 0.002, "block size " + juce::String (blockSize));
                    }
            }

            beginTest ("Host Lock repeats exactly with Symmetry below 100% too");
            {
                auto p = productDefaults();
                p.symmetry01 = 0.5f;
                p.phaseMode = 2;
                p.hostBeatsPerSecond = 2.0;
                HelixEngine engine;
                engine.prepare (sr, 512, 2);
                engine.primeParameters (p);
                juce::AudioBuffer<float> buffer (2, 512);
                const auto play = [&] (double fromPpq, int blocks)
                {
                    p.hostIsPlaying = true;
                    for (int block = 0; block < blocks; ++block)
                    {
                        p.hostPpqPosition = fromPpq + block * 512.0 / sr * p.hostBeatsPerSecond;
                        buffer.clear();
                        engine.setParameters (p);
                        engine.process (buffer, 2);
                    }
                    p.hostIsPlaying = false;
                    engine.setParameters (p);
                    return engine.getVisualState().thetaB;
                };
                const float first = play (16.0, 300);
                for (int i = 0; i < 137; ++i) // idle for a while, drifting on
                {
                    buffer.clear();
                    engine.setParameters (p);
                    engine.process (buffer, 2);
                }
                const float second = play (16.0, 300);
                expectWithinAbsoluteError (orbitmath::shortestAngleDelta (first, second), 0.0, 1.0e-4);
                // Reaching the same place by another route: play in from earlier.
                engine.process (buffer, 2);
                const float third = play (16.0 - 200 * 512.0 / sr * 2.0, 500);
                expectWithinAbsoluteError (orbitmath::shortestAngleDelta (first, third), 0.0, 1.0e-3);
            }

            beginTest ("Core has no effect at all under NULL CORE");
            {
                auto p = productDefaults();
                p.mix01 = 1.0f;
                p.nullCore = true;
                p.stereoPreserve01 = 0.0f;
                const double without = sineGainDb (p, 1000.0, 9.4);
                p.core01 = 1.0f;
                expectWithinAbsoluteError (sineGainDb (p, 1000.0, 9.4), without, 0.01);
            }

            beginTest ("Host Lock free-runs when the host reports no position");
            {
                HelixEngine engine;
                engine.prepare (sr, 480, 2);
                HelixEngine::Parameters p;
                p.phaseMode = 2;
                p.hostIsPlaying = true;
                p.hostHasPpq = false;
                p.rateHz = 1.0f;
                engine.primeParameters (p);
                juce::AudioBuffer<float> buffer (2, 480);
                buffer.clear();
                for (int i = 0; i < 25; ++i) // 0.25 s = a quarter turn
                {
                    engine.setParameters (p);
                    engine.process (buffer, 2);
                }
                expectWithinAbsoluteError (engine.getVisualState().phaseA, orbitmath::pi * 0.5, 0.01);
            }

            beginTest ("The output does not depend on the block size");
            {
                constexpr int total = 48000;
                const auto render = [&] (int blockSize)
                {
                    HelixEngine engine;
                    engine.prepare (sr, blockSize, 2);
                    auto p = productDefaults();
                    p.rateHz = 3.0f;
                    p.symmetry01 = 0.6f;
                    p.character = 2;
                    engine.primeParameters (p);

                    juce::AudioBuffer<float> audio (2, total);
                    juce::Random random { 77 };
                    for (int n = 0; n < total; ++n)
                        for (int ch = 0; ch < 2; ++ch)
                            audio.setSample (ch, n, 0.4f * (random.nextFloat() * 2.0f - 1.0f));

                    for (int start = 0; start < total; start += blockSize)
                    {
                        const int count = juce::jmin (blockSize, total - start);
                        juce::AudioBuffer<float> view (audio.getArrayOfWritePointers(), 2, start, count);
                        engine.setParameters (p);
                        engine.process (view, 2);
                    }
                    return audio;
                };

                const auto reference = render (512);
                for (const int blockSize : { 1, 37, 4096 })
                {
                    const auto other = render (blockSize);
                    float worst = 0.0f;
                    for (int ch = 0; ch < 2; ++ch)
                        for (int n = 0; n < total; ++n)
                            worst = juce::jmax (worst, std::abs (reference.getSample (ch, n) - other.getSample (ch, n)));
                    expectLessThan (worst, 1.0e-6f, "block size " + juce::String (blockSize));
                }
            }

            beginTest ("Character, Bass Anchor and transport jumps never click");
            {
                auto p = productDefaults();
                p.mix01 = 1.0f;
                const float steady = roughnessAcross (p, [] (auto&, int) {});

                const float character = roughnessAcross (p, [] (auto& q, int block) { q.character = block < 50 ? 0 : 2; });
                const float anchor = roughnessAcross (p, [] (auto& q, int block) { q.bassAnchorHz = block < 50 ? 20.0f : 300.0f; });

                p.phaseMode = 2;
                p.hostIsPlaying = true;
                p.hostBeatsPerSecond = 2.0;
                const float jump = roughnessAcross (p, [] (auto& q, int block)
                {
                    q.hostPpqPosition = block * 0.02 + (block < 50 ? 0.0 : 1.7);
                });

                expectLessThan (character, steady + 1.0e-3f);
                expectLessThan (anchor, steady + 1.0e-3f);
                expectLessThan (jump, steady + 1.0e-3f);

                // Pressing play while a preset change is still crossfading.
                const float overlapping = roughnessAcross (p, [] (auto& q, int block)
                {
                    q.twistMs = block < 50 ? 0.0f : 20.0f;
                    q.hostIsPlaying = block >= 51;
                    q.hostPpqPosition = 1.3 + juce::jmax (0, block - 51) * 0.02;
                });
                expectLessThan (overlapping, steady + 1.0e-3f);
            }

            beginTest ("Changing Twist, Depth or Character never sweeps the pitch");
            {
                // Sweeping a tap by d ms in t ms transposes by d/t. A phase
                // comparison cannot tell that from a crossfade, a fast
                // spectrum can: 20 ms in 50 ms moves 1 kHz to 600 Hz, where
                // there is nothing otherwise.
                const auto leakDb = [] (const std::function<void (HelixEngine::Parameters&)>& change)
                {
                    constexpr int blockSize = 64;
                    auto p = productDefaults();
                    p.mix01 = 1.0f;
                    p.twistMs = 0.0f;
                    p.depth01 = 0.0f;
                    HelixEngine engine;
                    engine.prepare (sr, blockSize, 2);
                    engine.primeParameters (p);

                    // Hann-windowed 60 ms DFT at 600 Hz and 1 kHz over the change.
                    const int start = (int) (0.49 * sr), length = (int) (0.06 * sr);
                    std::complex<double> off, on;
                    juce::AudioBuffer<float> buffer (2, blockSize);
                    for (int position = 0; position < start + length; position += blockSize)
                    {
                        for (int n = 0; n < blockSize; ++n)
                        {
                            const auto x = (float) (0.5 * std::sin (orbitmath::twoPi * 1000.0 * (position + n) / sr));
                            buffer.setSample (0, n, x);
                            buffer.setSample (1, n, x);
                        }
                        if (position >= (int) (0.5 * sr))
                            change (p);
                        engine.setParameters (p);
                        engine.process (buffer, 2);
                        for (int n = 0; n < blockSize; ++n)
                        {
                            const int i = position + n - start;
                            if (i < 0 || i >= length)
                                continue;
                            const double y = buffer.getSample (0, n) * (0.5 - 0.5 * std::cos (orbitmath::twoPi * i / length));
                            off += y * std::polar (1.0, -orbitmath::twoPi * 600.0 * i / sr);
                            on  += y * std::polar (1.0, -orbitmath::twoPi * 1000.0 * i / sr);
                        }
                    }
                    return 20.0 * std::log10 (std::abs (off) / std::abs (on));
                };

                const double twist = leakDb ([] (auto& p) { p.twistMs = 20.0f; });
                const double depth = leakDb ([] (auto& p) { p.depth01 = 1.0f; p.character = 2; });
                logMessage ("  leak at 600 Hz: twist " + juce::String (twist, 1) + " dB, depth+character " + juce::String (depth, 1) + " dB");
                expectLessThan (twist, -50.0);
                expectLessThan (depth, -60.0);
            }

            beginTest ("Direction applies in Free mode too, and the visual history follows it");
            {
                HelixEngine engine;
                engine.prepare (sr, 480, 2);
                HelixEngine::Parameters p;
                p.rateHz = 1.0f;
                p.clockwise = false;
                engine.primeParameters (p);
                juce::AudioBuffer<float> buffer (2, 480);
                buffer.clear();

                ui::HelixHistory history;
                history.reset ({ engine.getVisualState().phaseA, orbitmath::pi, 0.8 });
                for (int i = 0; i < 50; ++i)
                {
                    engine.setParameters (p);
                    engine.process (buffer, 2);
                    const auto state = engine.getVisualState();
                    history.advance ({ state.phaseA, orbitmath::pi, 0.8 });
                }

                const double expected = -orbitmath::pi; // half a second at 1 Hz
                expectWithinAbsoluteError (orbitmath::shortestAngleDelta (engine.getVisualState().phaseA, expected), 0.0, 0.01);
                // Older samples lie at larger angles, one grid step apart.
                expectWithinAbsoluteError (history.at (1).phaseA - history.at (0).phaseA, ui::HelixHistory::angleStep, 1.0e-6);
                expect (history.ageOf (0) >= 0.0 && history.ageOf (0) < history.ageOf (1));
            }

            beginTest ("A history sample keeps its sequence number as it ages");
            {
                ui::HelixHistory history;
                history.reset ({ 0.0, orbitmath::pi, 0.8 });
                const int sequence = history.sequenceOf (0);
                history.advance ({ 3.5 * ui::HelixHistory::angleStep, orbitmath::pi, 0.8 });
                expectEquals (history.sequenceOf (3), sequence);
            }

            beginTest ("One corrupt sample does not silence or poison the plugin");
            {
                for (const float bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1.0e30f })
                {
                    HelixEngine engine;
                    engine.prepare (sr, 480, 2);
                    const auto p = productDefaults();
                    engine.primeParameters (p);
                    juce::AudioBuffer<float> buffer (2, 480);
                    float peak = 0.0f;
                    for (int block = 0; block < 100; ++block)
                    {
                        for (int ch = 0; ch < 2; ++ch)
                            for (int n = 0; n < 480; ++n)
                                buffer.setSample (ch, n, 0.25f * std::sin ((float) n * 0.0523598776f)); // 400 Hz
                        if (block == 10)
                            buffer.setSample (0, 100, bad);
                        engine.setParameters (p);
                        engine.process (buffer, 2);
                        if (block > 11)
                            peak = juce::jmax (peak, buffer.getMagnitude (0, 480));
                    }
                    expect (std::isfinite (peak) && peak > 0.1f && peak < 0.6f, "peak " + juce::String (peak));
                }
            }

            beginTest ("FractionalDelay is exact at whole samples and flat in the treble between them");
            {
                FractionalDelay delay;
                delay.prepare (64);
                const double omega = orbitmath::twoPi * 12000.0 / sr;
                for (int n = 0; n < 400; ++n)
                    delay.push ((float) std::sin (omega * n));

                for (const float d : { 0.0f, 1.0f, 2.0f, 3.0f, 17.0f, 64.0f })
                    expectWithinAbsoluteError (delay.read (d), (float) std::sin (omega * (399.0 - (double) d)), 1.0e-5f);

                // Quadrature pair of reads gives the amplitude at a half-sample position.
                const double a = delay.read (20.5f), b = delay.read (21.5f); // a quarter period apart at 12 kHz
                expectWithinAbsoluteError (20.0 * std::log10 (std::sqrt (a * a + b * b)), 0.0, 0.3);
            }
        }
    };

    static EngineQualityTests engineQualityTests;
}
