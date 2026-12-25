#pragma once

#include <juce_core/juce_core.h>
#include <functional>
#include "dsp/HelixEngine.h"

/** Drives a HelixEngine block by block, the way the processor does. */
struct EngineRig
{
    using Parameters = dnaorbit::dsp::HelixEngine::Parameters;
    using Signal = std::function<float (int channel, int position)>;

    explicit EngineRig (const Parameters& p, int blockSizeToUse = 480, double rate = 48000.0)
        : parameters (p), blockSize (blockSizeToUse), sampleRate (rate), buffer (2, blockSizeToUse)
    {
        engine.prepare (sampleRate, blockSize, 2);
        engine.primeParameters (parameters);
    }

    static Signal sine (double frequency, float level = 0.3f, double rate = 48000.0)
    {
        return [=] (int, int n) { return level * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * n / rate); };
    }

    static Signal silence() { return [] (int, int) { return 0.0f; }; }

    /** Reproducible noise that is a function of time alone, however it is cut into blocks. */
    static Signal noise (float level, bool sameOnBoth)
    {
        return [=] (int channel, int n)
        {
            auto x = (juce::uint32) n * 2654435761u + (sameOnBoth ? 0u : (juce::uint32) channel * 97531u);
            x ^= x >> 15; x *= 2246822519u; x ^= x >> 13; x *= 3266489917u; x ^= x >> 16;
            return level * ((float) x / 2147483648.0f - 1.0f);
        };
    }

    void block (const Signal& signal)
    {
        input.setSize (2, blockSize, false, false, true);
        for (int channel = 0; channel < 2; ++channel)
            for (int n = 0; n < blockSize; ++n)
                input.setSample (channel, n, signal (channel, position + n));
        buffer.makeCopyOf (input);
        engine.setParameters (parameters);
        engine.process (buffer, 2);
        position += blockSize;
    }

    /** Runs for a while and returns everything that came out. */
    juce::AudioBuffer<float> run (double seconds, const Signal& signal)
    {
        const int blocks = juce::jmax (1, (int) std::ceil (seconds * sampleRate / blockSize));
        juce::AudioBuffer<float> result (2, blocks * blockSize);
        for (int i = 0; i < blocks; ++i)
        {
            block (signal);
            for (int channel = 0; channel < 2; ++channel)
                result.copyFrom (channel, i * blockSize, buffer, channel, 0, blockSize);
        }
        return result;
    }

    double turns() const { return engine.getVisualState().turns; }

    dnaorbit::dsp::HelixEngine engine;
    Parameters parameters;
    int blockSize, position = 0;
    double sampleRate;
    juce::AudioBuffer<float> buffer, input;
};
